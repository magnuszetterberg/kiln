#include "kiln/render/instance_list.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace kiln {
namespace {

// Small enough that most of a cluster at the edge of the picture is in it.
constexpr uint32_t kClusterSize = 64;

void include(Bounds& all, const Bounds& more) {
    all.low = glm::min(all.low, more.low);
    all.high = glm::max(all.high, more.high);
}

}  // namespace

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

bool InstanceList::start_frame(std::vector<Copies> copies) {
    const bool changed = copies != copies_;
    if (changed) {
        copies_ = std::move(copies);
        fields_.clear();
        clusters_.clear();
        still_ = 0;
        ++version_;
    }
    instances_.resize(still_);
    spheres_.resize(still_);
    scales_.resize(still_);
    if (!changed) return false;
    for (const Copies& entry : copies_) add_copies(entry);
    still_ = instances_.size();
    return true;
}

uint32_t InstanceList::add(const GpuInstance& instance, const Sphere& sphere, float scale) {
    instances_.push_back(instance);
    spheres_.push_back(sphere);
    scales_.push_back(scale);
    return static_cast<uint32_t>(instances_.size() - 1);
}

void InstanceList::add_copies(const Copies& copies) {
    const std::vector<glm::mat4>& places = *copies.places;
    const uint32_t count = static_cast<uint32_t>(places.size());
    Field field{static_cast<uint32_t>(instances_.size()), count,
                static_cast<uint32_t>(clusters_.size()), 0};
    for (uint32_t start = 0; start < count; start += kClusterSize) {
        Cluster cluster;
        cluster.first = field.first + start;
        cluster.count = std::min(kClusterSize, count - start);
        cluster.bounds = {glm::vec3(INFINITY), glm::vec3(-INFINITY)};
        Bounds origins = cluster.bounds;
        for (uint32_t i = start; i < start + cluster.count; ++i) {
            const glm::mat4 world = copies.world * places[i];
            const Extent extent = extent_of(copies.bounds, world, copies.reach);
            add({world, world, glm::uvec4(copies.material, 0, copies.decals ? 0 : 1, 0)},
                extent.sphere, extent.scale);
            include(cluster.bounds, extent.bounds);
            include(origins, {glm::vec3(world[3]), glm::vec3(world[3])});
            cluster.largest = std::max(cluster.largest, extent.sphere.radius);
        }
        cluster.sphere.center = (cluster.bounds.low + cluster.bounds.high) * 0.5f;
        cluster.places.center = (origins.low + origins.high) * 0.5f;
        for (uint32_t i = cluster.first; i < cluster.first + cluster.count; ++i) {
            const Sphere& sphere = spheres_[i];
            cluster.sphere.radius =
                std::max(cluster.sphere.radius,
                         glm::distance(sphere.center, cluster.sphere.center) + sphere.radius);
            cluster.places.radius =
                std::max(cluster.places.radius,
                         glm::distance(glm::vec3(instances_[i].world[3]), cluster.places.center));
        }
        clusters_.push_back(cluster);
        ++field.cluster_count;
    }
    fields_.push_back(field);
}

}  // namespace kiln
