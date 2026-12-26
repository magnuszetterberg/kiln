#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <vector>

#include "kiln/render/culling.h"

namespace kiln {

// Must match geometry.glsl.
struct GpuInstance {
    glm::mat4 world;
    glm::mat4 previous_world;
    glm::uvec4 material;
};

// Everything that can be drawn in a frame, with the same index in every list. Copies come first.
// They stand still, so what is known about them stays from frame to frame, and only what is new is
// calculated again.
class InstanceList {
public:
    // Copies that are next to each other, which can be left out together.
    struct Cluster {
        uint32_t first = 0;
        uint32_t count = 0;
        Sphere sphere;         // around all of them
        float largest = 0.0f;  // radius of a single one
        Sphere places;         // around their origins
        Bounds bounds;
    };
    // What the copies of one mesh depend on.
    struct Copies {
        std::shared_ptr<const std::vector<glm::mat4>> places;
        glm::mat4 world{1.0f};
        uint32_t mesh = 0;
        uint32_t material = 0;
        bool decals = true;
        Bounds bounds;       // of the mesh
        float reach = 0.0f;  // how far a shader may move its vertices

        bool operator==(const Copies&) const = default;
    };
    // Where they are in the lists.
    struct Field {
        uint32_t first = 0;
        uint32_t count = 0;
        uint32_t first_cluster = 0;
        uint32_t cluster_count = 0;
    };

    // Forgets everything but the copies, and makes those again if they have changed. Returns true
    // if it did. The fields have the same order as the copies.
    bool start_frame(std::vector<Copies> copies);
    // Adds something that is not a copy. Returns its index.
    uint32_t add(const GpuInstance& instance, const Sphere& sphere, float scale);

    size_t size() const { return instances_.size(); }
    // How many copies there are.
    size_t still() const { return still_; }
    // Counts how often the copies have changed.
    uint64_t version() const { return version_; }
    const std::vector<Field>& fields() const { return fields_; }
    const std::vector<Cluster>& clusters() const { return clusters_; }
    const std::vector<GpuInstance>& instances() const { return instances_; }
    const std::vector<Sphere>& spheres() const { return spheres_; }
    // How much each one is enlarged.
    const std::vector<float>& scales() const { return scales_; }

private:
    void add_copies(const Copies& copies);

    std::vector<Copies> copies_;
    std::vector<Field> fields_;
    std::vector<Cluster> clusters_;
    std::vector<GpuInstance> instances_;
    std::vector<Sphere> spheres_;
    std::vector<float> scales_;
    size_t still_ = 0;
    uint64_t version_ = 0;
};

// Around an instance of a mesh with these bounds, whose vertices may move this far.
struct Extent {
    Sphere sphere;
    Bounds bounds;
    float scale = 1.0f;
};
Extent extent_of(const Bounds& mesh, const glm::mat4& world, float reach);

}  // namespace kiln
