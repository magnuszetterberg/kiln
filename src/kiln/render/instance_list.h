#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

#include "kiln/render/culling.h"

namespace kiln {

// Must match geometry.glsl.
struct GpuInstance {
    glm::mat4 world;
    glm::mat4 previous_world;
    glm::uvec4 material;
};

// Set in the first number of what to draw if its vertices slide toward simpler levels. Must match
// geometry.glsl.
constexpr uint32_t kSlides = 0x80000000u;

// Everything that is drawn in a frame and is not a copy, with the same index in every list.
class InstanceList {
public:
    void clear();
    // Returns its index.
    uint32_t add(const GpuInstance& instance, const Sphere& sphere, float scale);

    size_t size() const { return instances_.size(); }
    const std::vector<GpuInstance>& instances() const { return instances_; }
    const std::vector<Sphere>& spheres() const { return spheres_; }
    // How much each one is enlarged.
    const std::vector<float>& scales() const { return scales_; }

private:
    std::vector<GpuInstance> instances_;
    std::vector<Sphere> spheres_;
    std::vector<float> scales_;
};

// Around an instance of a mesh with these bounds, whose vertices may move this far.
struct Extent {
    Sphere sphere;
    Bounds bounds;
    float scale = 1.0f;
};
Extent extent_of(const Bounds& mesh, const glm::mat4& world, float reach);

}  // namespace kiln
