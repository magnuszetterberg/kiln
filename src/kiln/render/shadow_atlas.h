#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

#include "kiln/core/hash.h"
#include "kiln/render/culling.h"
#include "kiln/render/shadows.h"

namespace kiln {

// Where shadow maps are stored: square tiles of a few large textures. A map stays in its tile for
// as long as its light does not move, so that it is only drawn again when something in it changes.
class ShadowAtlas {
public:
    struct Tile {
        uint32_t layer = 0;
        uint32_t y = 0;  // of the top left corner, in pixels
        uint32_t x = 0;
        uint32_t size = 0;
        auto operator<=>(const Tile&) const = default;
    };

    // The largest tiles are as large as a layer.
    explicit ShadowAtlas(uint32_t resolution);

    // Gives every view of a plan a tile, and fills in what depends on it.
    void place(ShadowPlan& plan);
    const Tile& tile(size_t view) const { return entries_[used_[view]].tile; }
    // How many layers the texture needs.
    uint32_t layers() const { return layers_; }

    // Numbers that stand for what is in a map, and for how detailed it is.
    struct Look {
        uint64_t things = 0;
        uint64_t detail = 0;
        // The order in which things are added does not matter.
        void add(const Look& other) {
            things += mix_hash(0, other.things);
            detail += mix_hash(0, other.detail);
        }
        bool operator==(const Look&) const = default;
    };
    // A part of a tile, in pixels from its corner. Empty if high is not above low.
    struct Area {
        glm::uvec2 low{UINT32_MAX};
        glm::uvec2 high{0};
        bool empty() const { return low.x >= high.x || low.y >= high.y; }
        void add(const Area& other) {
            low = glm::min(low, other.low);
            high = glm::max(high, other.high);
        }
    };
    // How a map that must be drawn starts.
    enum class Start {
        kEmpty,
        kEmptyAndKeep,  // a copy of what stands still is worth making
        kKept,          // from that copy, so that only what moves has to be drawn
    };
    struct Refresh {
        Start start = Start::kEmpty;
        Area area;  // for kKept: what is different from the copy, or will be
    };
    enum class Change {
        kNone,
        kThings,
        kDetail,  // only the detail
        kWaits,   // only the detail, and the map stays like it is for now
    };
    // Stands for everything near the light.
    struct Nearby {
        uint64_t all = 0;
        uint64_t things = 0;  // without what depends on the camera
    };
    // Nearby stands for everything near the light. A map does not have to be drawn if that is the
    // same as before, or else if there is no change in what it shows.
    bool same_nearby(size_t view, uint64_t nearby) const;
    // Unless there is none, or it waits, the map must be drawn now.
    Change look_at(size_t view, const Nearby& nearby, const Look& look, bool can_wait);
    // For a map that is drawn now. Still stands for everything in it that has not moved lately, and
    // moving is where the rest is.
    Refresh refresh(size_t view, const Look& still, const Area& moving);
    // Whether the map of a light that nobody sees can stay like it is, because the same things are
    // near it. Its detail follows once it is seen.
    bool can_stay(size_t view, uint64_t things);
    // For how many frames in a row a map has waited.
    int waited(size_t view) const { return entries_[used_[view]].waited; }
    // Whether it is already known that a map could wait, because nothing near the light has changed
    // since then. If so, it waits for another frame.
    bool waits_again(size_t view, uint64_t nearby);

    // The textures were replaced, so that all maps must be drawn again.
    void forget_contents();
    // Pictures that must not depend on what came before start from here.
    void clear();

private:
    struct Entry {
        uint64_t key = 0;  // stands for the view
        Tile tile;
        std::optional<uint64_t> nearby;
        uint64_t things_nearby = 0;
        std::optional<Look> look;
        std::optional<Look> kept;         // what the copy has
        std::optional<Look> drawn_still;  // what the map has, apart from what is in the area
        Area drawn_moving;
        int waited = 0;                    // frames in a row
        std::optional<uint64_t> waits_at;  // what was nearby then
        bool in_use = false;
    };
    bool try_place(const ShadowPlan& plan);
    std::optional<Tile> allocate(uint32_t level);
    void release(Tile tile);
    uint32_t level_of(uint32_t size) const;

    uint32_t resolution_;
    uint32_t layers_ = 0;
    std::vector<Entry> entries_;
    std::unordered_map<uint64_t, size_t> by_view_;  // index into entries
    std::vector<size_t> used_;                      // index into entries for each view
    std::array<std::set<Tile>, kShadowSizes> free_;
};

// The part of a map that something in a sphere can be in, and a bit more.
ShadowAtlas::Area area_in_map(const ShadowView& view, const Sphere& sphere, uint32_t size);

}  // namespace kiln
