#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <span>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/scene/struct_type.h"

namespace kiln {

struct Terrain;

// Places where one entity shows its mesh, such as all trees of a forest.
struct Copy {
    glm::vec3 position{0.0f};
    float turn = 0.0f;  // degrees around Y
    float size = 1.0f;

    glm::mat4 matrix() const;
};

inline constexpr const char* kCopiesSuffix = ".copies.json";

std::vector<Copy> load_copies(const std::filesystem::path& path, Errors& errors);

// The same in 16 bytes. Must match copies.glsl.
struct PackedCopy {
    glm::vec3 position{0.0f};
    uint32_t turn_and_size = 0;  // the turn in 65536 steps, and the size as a half float

    explicit PackedCopy(const Copy& copy);
    PackedCopy() = default;
    Copy unpack() const;
};
static_assert(sizeof(PackedCopy) == 16);

// Something that grows on a landscape, such as grass.
struct CoverSettings {
    float density = 1.0f;  // for each square meter
    float min_size = 1.0f;
    float max_size = 1.0f;
    float max_slope = 90.0f;  // degrees
    uint32_t seed = 0;

    bool operator==(const CoverSettings&) const = default;
};
// How much of it grows where. White is everywhere. Empty for a landscape without layers.
struct CoverMask {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> pixels;
};
// Copies that are not stored, but follow from their number. Must match grow_copies.comp.
struct Cover {
    // The lowest and highest place in a square, or low above high if nothing grows there.
    struct Range {
        uint16_t low = UINT16_MAX;
        uint16_t high = 0;
    };
    std::shared_ptr<const Terrain> terrain;
    CoverSettings settings;
    float side = 0.0f;            // of the square around the landscape that is split into tiles
    uint32_t across = 0;          // of growth
    std::vector<uint8_t> growth;  // squares that cover the landscape, row by row
    // Of the whole square, then of its four quarters, and so on, row by row.
    std::vector<std::vector<Range>> ranges;
};

// All copies of a file, in parts that can be looked at, loaded, and left out by themselves.
//
// Many copies are split into layers. The coarsest one has every 64th of them, evenly spread over
// the whole area, and each further one adds three times as many as there are before it. So
// something far away needs only the first layers, and nothing is stored twice.
//
// What grows on a landscape has the same layers, but only its number and settings are stored. The
// tiles of a layer are squares of the same size, and the next one has four of them in each.
class CopyTiles {
public:
    static constexpr uint32_t kPerCluster = 64;
    // Parts of this size are sent to the GPU, or taken away from it.
    static constexpr uint32_t kPerPage = 1024;
    // Fewer copies than this have a single layer.
    static constexpr uint32_t kManyCopies = 4096;

    struct Box {
        glm::vec3 low{INFINITY};
        glm::vec3 high{-INFINITY};
    };
    // Something around the positions of copies, with the sizes of the largest and smallest one.
    struct Node {
        Box box;
        float largest = 0.0f;
        float smallest = INFINITY;
    };
    // Copies that are next to each other. Always starts at a multiple of kPerCluster.
    struct Cluster {
        uint32_t first = 0;
        uint32_t count = 0;
    };
    struct Layer {
        // Which share of all copies is in the layers before it, and in those and this one.
        float from = 0.0f;
        float to = 1.0f;
        uint32_t first_cluster = 0;
        uint32_t cluster_count = 0;
        uint32_t first_copy = 0;
        // Those of the clusters, then one for every four of them, and so on, up to a single one.
        // Empty for a cover.
        std::vector<std::vector<Node>> levels;
        // For a cover: how often its square is split in half until there are pages.
        uint32_t splits = 0;
    };

    explicit CopyTiles(const std::vector<Copy>& copies);
    // Fails if there would be too many.
    static Result<CopyTiles> grow(std::shared_ptr<const Terrain> terrain, const CoverMask& mask,
                                  const CoverSettings& settings);

    // Null if the copies are stored.
    const Cover* cover() const { return cover_.get(); }
    // Layers start at a new page, so there are gaps, which have a size of 0. Those of a cover are
    // where nothing grows. Empty for a cover.
    std::span<const PackedCopy> copies() const { return copies_; }
    Copy copy(uint32_t index) const { return cover_ ? grown(index) : copies_[index].unpack(); }
    Cluster cluster(const Layer& layer, uint32_t number) const {
        return cover_ ? Cluster{layer.first_copy + number * kPerCluster, kPerCluster}
                      : clusters_[layer.first_cluster + number];
    }
    std::span<const Layer> layers() const { return layers_; }
    uint32_t page_count() const { return page_count_; }
    // Without the gaps. For a cover, as if it grew everywhere.
    size_t count() const { return count_; }
    float mean_size() const { return mean_size_; }

    // Not for a cover.
    template <typename Found>
    void for_each(Found found) const {
        for (const Cluster& cluster : clusters_) {
            for (uint32_t i = cluster.first; i < cluster.first + cluster.count; ++i) {
                found(copies_[i].unpack());
            }
        }
    }

    // Looks at the nodes of a layer from the top. Enter gets each one, and what its parent made of
    // the state. It returns false to leave the node out. Found gets the number within the layer of
    // each cluster or page that remains, its node, and the state.
    enum class Part : size_t { kCluster = 0, kPage = 2 };
    template <typename State, typename Enter, typename Found>
    void visit(const Layer& layer, Part part, const State& start, Enter enter, Found found) const {
        if (!cover_ && layer.levels.empty()) return;
        const size_t top = top_level(layer);
        visit_node(layer, top, std::min(static_cast<size_t>(part), top), 0, start, enter, found);
    }

private:
    static constexpr uint32_t kChildren = 4;
    static_assert(kPerCluster * kChildren * kChildren == kPerPage);

    template <typename State, typename Enter, typename Found>
    void visit_node(const Layer& layer, size_t level, size_t last, uint32_t index, State state,
                    Enter& enter, Found& found) const {
        const Node node = cover_ ? grown_node(layer, level, index) : layer.levels[level][index];
        if (node.largest == 0.0f || !enter(node, state)) return;
        if (level == last) {
            found(index, node, state);
            return;
        }
        uint32_t end = index * kChildren + kChildren;
        if (!cover_) end = std::min(end, static_cast<uint32_t>(layer.levels[level - 1].size()));
        for (uint32_t i = index * kChildren; i < end; ++i) {
            visit_node(layer, level - 1, last, i, state, enter, found);
        }
    }
    size_t top_level(const Layer& layer) const {
        return cover_ ? layer.splits + static_cast<size_t>(Part::kPage) : layer.levels.size() - 1;
    }
    void add_layer(const std::vector<Copy>& copies, float from, float to);
    Copy grown(uint32_t index) const;
    Node grown_node(const Layer& layer, size_t level, uint32_t index) const;

    std::vector<PackedCopy> copies_;
    std::vector<Cluster> clusters_;
    std::vector<Layer> layers_;
    std::shared_ptr<const Cover> cover_;
    uint32_t page_count_ = 0;
    size_t count_ = 0;
    float mean_size_ = 1.0f;
};

// Which copies are shown at a distance. From where they are small, fewer and fewer remain, and
// those grow, so that together they always cover as much of the picture. Must match
// cull_copies.comp.
struct Thinning {
    // Copies fade out over this share of the way to being left out.
    static constexpr float kFade = 0.3f;
    static constexpr float kLeast = 1.0f / 64.0f;

    // Copies with a rank below this are shown. All of them are if it is above 1. Full is the
    // distance from which on there are fewer, or 0 for never.
    static float limit(float distance, float full);
    // How much those that remain grow.
    static float growth(float limit);
    // How much of its size one still has.
    static float fade(float limit, float rank);
    // From 0 to 1. Those of a layer lie between its shares, and neighbors differ a lot.
    static float rank(const CopyTiles::Layer& layer, uint32_t index_in_layer);
};

}  // namespace kiln
