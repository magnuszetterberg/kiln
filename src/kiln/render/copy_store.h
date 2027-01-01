#pragma once

#include <nvrhi/nvrhi.h>
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "kiln/assets/copies.h"
#include "kiln/render/compute_pass.h"
#include "kiln/render/culling.h"

namespace kiln {

// The copies of meshes, on the GPU as far as the camera needs them. They come in pages, and a page
// is only there while something in it can be seen from this distance, in whichever direction. All
// pages together never take more than a fixed amount of memory. If that is not enough, there are
// fewer and larger copies in the distance.
class CopyStore {
public:
    // What shaders read to draw something. See read_instance in geometry.glsl.
    struct Entry {
        uint32_t index = 0;
        uint32_t field = 0;  // 0 for an instance that is not a copy
    };
    // All copies of one mesh.
    struct Field {
        std::shared_ptr<const CopyTiles> tiles;
        glm::mat4 world{1.0f};
        Bounds bounds;  // of the mesh
        uint32_t material = 0;
        bool decals = true;
        bool see_through = false;
        std::vector<MeshLevel> levels;
        bool slides = false;  // whether levels slide into each other
        float reach = 0.0f;   // how far a shader may move its vertices
        float least = 0.0f;   // distances from the camera
        float most = 0.0f;    // or 0
        float fades = 0.0f;   // over so many meters before that they get smaller
        uint32_t ground = 0;  // for a cover: where its landscape starts in the heights
        // The camera also sees them this far outside of the limits, as a share of these, where
        // gbuffer.vert dissolves them. Everything else has one mesh in each place.
        float margin = 0.0f;
    };
    struct Eye {
        glm::vec3 place{0.0f};
        float pixels_at_one_meter = 1.0f;
        float allowed_error = 0.0f;  // of simpler meshes, in pixels
        bool thins = true;           // whether there may be fewer in the distance
        bool in_steps = false;       // whether distance limits follow it in steps in shadow maps
    };
    // Copies that are next to each other.
    struct Part {
        uint32_t field = 0;
        uint32_t first = 0;  // on the GPU
        uint32_t count = 0;
        const CopyTiles::Layer* layer = nullptr;
        uint32_t first_in_file = 0;
        Sphere sphere;         // around all of them
        float largest = 0.0f;  // radius of a single one
        uint8_t finest = 0;    // the levels that they may need
        uint8_t coarsest = 0;
        // Whether the distance limits decide which of them are shown.
        bool varies = false;
        // Whether the eye of the view does, and how large and with which level, or where vertices
        // are between two levels.
        bool varies_with_eye = false;
    };
    struct Shown {
        Entry entry;
        Sphere sphere;
        float scale = 1.0f;
        uint8_t level = 0;
        uint64_t id = 0;  // stays the same wherever it is on the GPU
    };
    // One for each part, for the shader that chooses what to draw. Must match cull_copies.comp.
    struct Work {
        glm::vec4 sphere{0.0f};
        uint32_t first = 0;
        uint32_t count = 0;
        uint32_t field = 0;
        uint32_t first_in_layer = 0;
        uint32_t draw = 0;  // of the finest level
        // From the lowest bit: 8 for the finest one, 8 for the coarsest one, 1 for whether they are
        // see-through, and 15 for the view.
        uint32_t levels = 0;
        float from = 0.0f;  // of the layer
        float to = 1.0f;
    };

    CopyStore(nvrhi::IDevice* device, uint64_t limit);

    // Sends pages to the GPU. In a hurry, all that are missing, and otherwise some in each frame.
    // Returns true if a buffer was replaced.
    bool start_frame(nvrhi::ICommandList* commands, std::vector<Field> fields, const Eye& eye,
                     nvrhi::IBuffer* heights, bool hurry);
    bool ready() const { return grow_.ready(); }

    size_t field_count() const { return fields_.size(); }
    // Whether so many pages came in this frame that something looks different, as after a jump.
    bool many_are_new() const { return many_are_new_; }
    // Changes only when copies do.
    uint64_t scene_version() const { return scene_version_; }
    nvrhi::IBuffer* copies() const { return copies_; }
    nvrhi::IBuffer* fields() const { return field_buffer_; }

    // Around everything within the distance limits. Returns false if there is nothing.
    bool bounds(size_t field, Bounds& bounds, float& nearest) const;
    using Test = std::function<bool(const Sphere& around, float largest)>;
    // A number for everything that decides which copies are in the shadow maps of a light, or 0 if
    // there are none. For the sun, it also changes with pages that are somewhere else, but is found
    // at once.
    uint64_t shadow_look(size_t field, const CullView& view) const;
    // The same for where the distance limits of a field are, and how many copies are left out.
    uint64_t limits_look(size_t field) const;
    // Adds what a view can see. The test can be null, and leaves out more.
    void find(size_t field, const CullView& view, const Test* test, std::vector<Part>& parts) const;
    // Calls found with each copy that the eye of a view shows.
    template <typename Found>
    void for_each(const Part& part, const CullView& view, Found found) const {
        for (uint32_t i = 0; i < part.count; ++i) {
            Shown shown;
            if (look_at(part, i, nullptr, view, shown)) found(shown);
        }
    }
    // For things that do not depend on the camera: every copy that passes the test and is within
    // the distance limits, for this distance. They must be held while the result is in use.
    using Distance = std::function<float(glm::vec3 place)>;
    std::vector<Part> find_all(size_t field, const Test& test) const;
    template <typename Found>
    void for_each(const Part& part, const Distance& distance, Found found) const {
        for (uint32_t i = 0; i < part.count; ++i) {
            Shown shown;
            if (look_at(part, i, &distance, from_camera(), shown)) found(shown);
        }
    }
    // Keeps the pages of parts on the GPU during this frame. Returns true if some have moved there,
    // so that what was found in them has other numbers now.
    bool hold(nvrhi::ICommandList* commands, std::vector<Part>& parts);
    glm::mat4 world(const Shown& copy) const;
    Work work(const Part& part, uint32_t first_draw, uint32_t view) const;

private:
    static constexpr uint32_t kNone = UINT32_MAX;

    struct Known {
        Field field;
        size_t set = 0;       // index into sets_
        float full = 0.0f;    // from this distance on there are fewer
        float scale = 1.0f;   // of the world matrix
        float away = 0.0f;    // how far the mesh gets from its origin
        float radius = 0.0f;  // of the mesh
        float allowed_error = 0.0f;
        glm::vec3 least_eye{0.0f};  // where shadow maps measure the limits from
        glm::vec3 most_eye{0.0f};
        glm::mat3 turned{1.0f};  // the absolute values of the world matrix
    };
    // The copies of one file, which several fields can share.
    struct Set {
        std::shared_ptr<const CopyTiles> tiles;
        std::vector<uint32_t> slots;  // of each page, or kNone
        std::vector<uint64_t> used;   // the last frame that needed each page
        nvrhi::BufferHandle growth;   // of a cover
        uint32_t ground = 0;
    };
    struct Slot {
        size_t set = 0;
        uint32_t page = 0;
        bool taken = false;
    };
    // A node as seen from the camera, or for a shadow map, from where it measures the limits.
    struct Place {
        glm::vec3 center;
        glm::vec3 half_size;
        float nearest;  // for the upper limit
        float farthest;
        float nearest_to_least;  // for the lower one
        float farthest_to_least;
        float nearest_to_eye;  // of a view
        float farthest_to_eye;
    };
    // A page that grows. Must match grow_copies.comp.
    struct Job {
        uint32_t first;
        uint32_t first_in_file;
        uint32_t first_in_layer;
        float side;
    };
    struct Need {
        float order;
        uint32_t set;
        uint32_t page;
        bool operator<(const Need& other) const { return order < other.order; }
    };

    Place place_of(const Known& known, const CopyTiles::Node& node) const;
    Place place_of(const Known& known, const CopyTiles::Node& node, const CullView& view) const;
    // The two halves of that. The first one takes much less time, and leaves out all distances.
    static Place box_of(const Known& known, const CopyTiles::Node& node);
    void add_distances(const Known& known, const CullView& view, Place& place) const;
    CullView from_camera() const {
        CullView view;
        view.eye = eye_.place;
        return view;
    }
    bool in_range(const Known& known, const Place& place, float more) const;
    bool look_at(const Part& part, uint32_t number, const Distance* distance, const CullView& view,
                 Shown& shown) const;
    Part part_of(size_t field, const CopyTiles::Layer& layer, uint32_t cluster, uint32_t slot,
                 const CopyTiles::Node& node, const Place& place, bool thins,
                 float eye_error) const;
    void measure();
    std::vector<Need> needs() const;
    bool resize(nvrhi::ICommandList* commands);
    // Returns the slot, or kNone if every page there is needed in this frame.
    uint32_t load(nvrhi::ICommandList* commands, uint32_t set, uint32_t page);
    // Runs the jobs that load has left.
    void grow(nvrhi::ICommandList* commands);

    nvrhi::IDevice* device_;
    uint32_t most_pages_;
    Eye eye_;
    float detail_ = 1.0f;  // below 1 if there is not enough room
    std::vector<Known> fields_;
    std::vector<Set> sets_;
    std::vector<Slot> slots_;
    std::vector<uint32_t> free_;
    nvrhi::BufferHandle copies_;
    nvrhi::BufferHandle field_buffer_;
    nvrhi::BufferHandle job_buffer_;
    nvrhi::BufferHandle heights_;
    ComputePass grow_;
    std::vector<std::pair<uint32_t, Job>> jobs_;  // with their set
    uint64_t version_ = 0;  // changes when copies do, or when pages come or go
    uint64_t scene_version_ = 0;
    bool many_are_new_ = false;
    uint64_t frame_ = 0;
};

}  // namespace kiln
