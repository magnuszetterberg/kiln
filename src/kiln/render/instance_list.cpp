#include "kiln/render/instance_list.h"

#include <algorithm>

namespace kiln {

Extent extent_of(const Bounds& mesh, const glm::mat4& world, float reach) {
    const glm::vec3 half_size = (mesh.high - mesh.low) * 0.5f;
    const glm::vec3 center(world * glm::vec4((mesh.low + mesh.high) * 0.5f, 1.0f));
    const glm::vec3 axes[] = {world[0], world[1], world[2]};
    Extent extent;
    extent.scale =
        std::max({glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2]), 1e-6f});
    extent.sphere = {center, glm::length(half_size) * extent.scale + reach};
    const glm::vec3 away = glm::abs(axes[0]) * half_size.x + glm::abs(axes[1]) * half_size.y +
                           glm::abs(axes[2]) * half_size.z + reach;
    extent.bounds = {center - away, center + away};
    return extent;
}

void InstanceList::clear() {
    instances_.clear();
    spheres_.clear();
    scales_.clear();
}

uint32_t InstanceList::add(const GpuInstance& instance, const Sphere& sphere, float scale) {
    instances_.push_back(instance);
    spheres_.push_back(sphere);
    scales_.push_back(scale);
    return static_cast<uint32_t>(instances_.size() - 1);
}

}  // namespace kiln
