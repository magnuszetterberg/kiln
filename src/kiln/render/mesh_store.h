#pragma once

#include <nvrhi/nvrhi.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "kiln/assets/geometry.h"
#include "kiln/render/culling.h"
#include "kiln/render/shadows.h"

namespace kiln {

// A vertex as shaders read it. Must match vertices.glsl.
struct PackedVertex {
    glm::vec3 position{0.0f};
    uint32_t normal = 0;
    glm::vec2 uv{0.0f};
    uint32_t tangent = 0;  // and the error of its slide
    int32_t slide = 0;     // how much further on the vertex is that it slides to
};
static_assert(sizeof(PackedVertex) == 32);
PackedVertex pack_vertex(const Vertex& vertex, uint32_t number, const Slide* slide);

// What of a mesh is on the GPU: all of it, or only the simpler levels.
struct MeshRange {
    static constexpr uint32_t kNone = UINT32_MAX;

    uint32_t index_count = 0;  // of the best level that is there
    uint32_t first_index = 0;
    int32_t first_vertex = 0;
    uint32_t vertex_count = 0;
    uint32_t first_skin = kNone;   // kNone if no bones can move it
    uint32_t first_shape = kNone;  // where its blend shapes begin in shapes(), or kNone
    Bounds bounds;
    std::vector<MeshLevel> levels;  // the simpler ones that are there
    uint32_t missing = 0;           // how many better levels are not there
    uint32_t id = 0;                // stays the same as long as the mesh is in use
    bool slides = false;            // whether levels slide into each other
    // Has the regions of the mesh. Null if it has none, or is not there.
    const Geometry* geometry = nullptr;
};

// All vertices that a bone has a share in, before it moves them.
struct BoneBounds {
    uint32_t bind = 0;  // its place in a pose
    Bounds bounds;
};

// The meshes on the GPU. If they are large, only the levels that the camera needs are there. The
// vertices and triangles of a mesh are sorted from the simplest level to the best one, so that the
// first part of them is always a complete mesh.
class MeshStore {
public:
    using Meshes = std::vector<std::shared_ptr<const Geometry>>;
    // Runs work that sends much to the GPU, before the commands of this frame.
    using Send = std::function<void(const std::function<void(nvrhi::ICommandList*)>&)>;
    struct Needs {
        // For each mesh, how large a pixel is on the instance where it is the smallest, before
        // scaling. 0 needs the whole mesh, and infinity only the simplest level.
        std::vector<float> pixel_sizes;
        float allowed_error = 0.0f;  // of simpler levels, in pixels
        uint32_t room = 0;           // for vertices that are made in each frame
        bool hurry = false;          // everything must be there now, however long it takes
    };

    // The limit is in bytes, for all meshes together. They only stay below it if they have levels.
    MeshStore(nvrhi::IDevice* device, uint64_t limit);

    // Must be followed by update. The list has nothing built-in.
    void set_meshes(const Meshes& meshes);
    // Whether only parts of the meshes are there. If not, no pixel sizes are needed.
    bool streams() const { return streams_; }
    // Returns true if a buffer was replaced.
    bool update(const Needs& needs, const Send& send);

    // The built-in meshes, and then the others.
    const std::vector<MeshRange>& ranges() const { return ranges_; }
    // Known before the update.
    const Bounds& bounds(size_t mesh) const { return entries_[shown_[mesh]].bounds; }
    // Empty if no bones can move it.
    const std::vector<BoneBounds>& bones(size_t mesh) const { return entries_[shown_[mesh]].bones; }
    uint32_t vertex_count(size_t mesh) const {
        return static_cast<uint32_t>(entries_[shown_[mesh]].mesh->vertices.size());
    }
    const MeshRange& patch() const { return patch_; }
    const MeshRange& block() const { return block_; }  // of a patch
    // All of a level, in parts with about kMeshPart indices. It is counted from the best one that
    // is there. Found out when they are first needed. They stay until the meshes change.
    std::span<const MeshPart> parts(size_t mesh, size_t level);
    // How many times the allowed error the levels can have, because there is no room for better
    // ones. At least 1. Whatever is drawn with this error or more is there, apart from what has
    // just come near.
    float error_scale() const { return std::max(scale_ * kAhead, 1.0f); }
    // Whether something better is still on its way.
    bool settled() const { return settled_; }

    nvrhi::IBuffer* vertices() const { return vertices_.buffer; }
    nvrhi::IBuffer* indices() const { return indices_.buffer; }
    nvrhi::IBuffer* skins() const { return skins_.buffer; }
    // What deform.comp reads.
    nvrhi::IBuffer* shapes() const { return shapes_.buffer; }
    // Where the room for vertices that are made in each frame begins.
    uint32_t room_begins() const { return static_cast<uint32_t>(vertices_.size); }

private:
    // Levels are loaded before the camera is close enough to see the difference.
    static constexpr float kAhead = 0.7f;

    struct Block {
        uint64_t first = 0;
        uint64_t count = 0;
    };
    // A buffer that is given away in blocks. Sizes are in elements.
    struct Pool {
        nvrhi::BufferDesc desc;
        uint64_t stride = 0;
        nvrhi::BufferHandle buffer;
        uint64_t size = 0;
        std::map<uint64_t, uint64_t> free;  // by where they begin

        std::optional<Block> take(uint64_t count);
        void give_back(Block block);
        uint64_t used() const;
    };
    struct Entry {
        std::shared_ptr<const Geometry> mesh;  // null if it is not used
        std::vector<MeshLevel> levels;         // without places
        Bounds bounds;
        std::vector<BoneBounds> bones;
        uint32_t id = 0;
        uint32_t best = 0;  // the best level that is there, where 0 is the whole mesh
        bool is_there = false;
        bool stays = false;  // built-in
        bool wanted = false;
        uint32_t target = 0;  // the best level that is needed
        float pixel_size = 0.0f;
        Block vertices, indices, skin, shapes;
        std::vector<std::vector<MeshPart>> parts;  // of each level, empty if nobody has asked
    };
    // A better version on its way.
    struct Arriving {
        size_t entry = 0;
        uint32_t best = 0;
        Block vertices, indices;
        uint64_t sent = 0;  // bytes, at first of vertices and then of indices
    };

    static uint64_t vertices_of(const Geometry& mesh, uint32_t best);
    static uint64_t indices_of(const Geometry& mesh, uint32_t best);
    static uint64_t bytes_of(const Geometry& mesh, uint32_t best);
    static uint32_t level_count(const Entry& entry);

    size_t add(std::shared_ptr<const Geometry> mesh);
    void choose_targets(const Needs& needs);
    void give_back(Entry& entry);
    // Gives back what is better than needed, and what is not used.
    void trim();
    std::vector<Block*> blocks_of(Block Entry::*block, Block Arriving::*arriving);
    void make_room();
    // Makes the buffer larger if it has to be. The first time, only what the scene needs.
    void reserve(Pool& pool, Block Entry::*block, Block Arriving::*arriving, uint64_t count,
                 bool again, const Send& send);
    // Puts all blocks next to each other in a new buffer.
    void move_all(Pool& pool, Block Entry::*block, Block Arriving::*arriving, uint64_t size,
                  const Send& send);
    void close_gaps(Pool& pool, Block Entry::*block, Block Arriving::*arriving, const Send& send);
    std::optional<Block> take(Pool& pool, Block Entry::*block, Block Arriving::*arriving,
                              uint64_t count, const Send& send);
    // Sends so many bytes at most, and returns how many. The entry changes when all are there.
    uint64_t send_some(uint64_t most, const Send& send);
    bool start_next(const Send& send);
    void send_all(const Send& send);
    // Skins and blend shapes are always there.
    void send_movements(const std::vector<size_t>& added, const Send& send);
    MeshRange range_of(const Entry& entry) const;

    nvrhi::IDevice* device_;
    uint64_t limit_;
    Pool vertices_, indices_, skins_, shapes_;
    uint32_t room_ = 0;
    bool room_is_there_ = true;
    bool is_empty_ = false;  // because everything has to be sent again
    std::vector<Entry> entries_;
    std::unordered_map<const Geometry*, size_t> by_mesh_;
    std::vector<size_t> shown_;  // index into entries_ for each range
    Meshes meshes_;
    std::vector<size_t> added_;  // entries that are new since the last update
    std::vector<MeshRange> ranges_;
    MeshRange patch_;
    MeshRange block_;
    std::optional<Arriving> arriving_;
    uint32_t next_id_ = 1;
    float scale_ = 1.0f;  // of the error that levels are chosen for, so that all have room
    bool streams_ = false;
    bool streamed_ = false;  // in the last update
    bool settled_ = true;
    bool replaced_ = false;
    bool changed_ = false;  // some range did
};

}  // namespace kiln
