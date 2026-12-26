#include "kiln/assets/levels.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <cstddef>
#include <utility>

#include "kiln/assets/crowds.h"

namespace kiln {

namespace {

// Below this many indices, drawing all of a mesh costs nothing.
constexpr size_t kWorthIt = 3 * 300;

// How many triangles a mesh needs at all distances, each time twice as far away as before.
size_t cost(const Geometry& geometry, float size) {
    size_t total = 0;
    for (float allowed = 0.001f * size; allowed < size; allowed *= 2.0f) {
        size_t count = geometry.indices.size();
        for (const Geometry::Level& level : geometry.levels) {
            if (level.error < allowed) count = level.indices.size();
        }
        total += count;
    }
    return total;
}

void add_simpler_shapes(Geometry& geometry) {
    constexpr size_t kMaxLevels = 5;
    constexpr float kShare = 0.4f;
    // Half of the size of the mesh. Such a level is only used where the mesh is a few pixels wide.
    constexpr float kMaxError = 0.5f;
    const float* const positions = &geometry.vertices[0].position.x;
    const float size = meshopt_simplifyScale(positions, geometry.vertices.size(), sizeof(Vertex));
    // U, the normal, and V follow each other in memory. Changes of UV count less, because images
    // often repeat many times.
    static_assert(offsetof(Vertex, v) - offsetof(Vertex, u) == 4 * sizeof(float));
    constexpr float kWeights[] = {0.1f, 0.5f, 0.5f, 0.5f, 0.1f};
    float error = 0.0f;
    const std::vector<uint32_t>* last = &geometry.indices;
    while (last->size() > kWorthIt && geometry.levels.size() < kMaxLevels) {
        Geometry::Level level;
        level.indices.resize(last->size());
        const size_t target =
            static_cast<size_t>(static_cast<float>(last->size()) * kShare) / 3 * 3;
        float step = 0.0f;
        size_t count = meshopt_simplifyWithAttributes(
            level.indices.data(), last->data(), last->size(), positions, geometry.vertices.size(),
            sizeof(Vertex), &geometry.vertices[0].u, sizeof(Vertex), kWeights, std::size(kWeights),
            nullptr, target, kMaxError, meshopt_SimplifyErrorClamped | meshopt_SimplifyPrune,
            &step);
        const auto too_many = [&] {
            return count == 0 ||
                   static_cast<float>(count) > 0.8f * static_cast<float>(last->size());
        };
        // A crowd of separate triangles, such as the needles of a tree, can only be merged by
        // moving points to where others are.
        if (too_many()) {
            count = meshopt_simplifySloppy(level.indices.data(), last->data(), last->size(),
                                           positions, geometry.vertices.size(), sizeof(Vertex),
                                           nullptr, target, kMaxError, &step);
        }
        if (too_many()) break;
        level.indices.resize(count);
        meshopt_optimizeVertexCache(level.indices.data(), level.indices.data(), count,
                                    geometry.vertices.size());
        // Each level starts from the one before, so their errors add up.
        error += step * size;
        level.error = error;
        geometry.levels.push_back(std::move(level));
        last = &geometry.levels.back().indices;
    }
}

}  // namespace

void add_levels(Geometry& geometry) {
    geometry.levels.clear();
    geometry.level_vertices.clear();
    if (geometry.indices.size() <= kWorthIt) return;
    Geometry crowd = geometry;
    add_crowd_levels(crowd);
    add_simpler_shapes(geometry);
    const float size = meshopt_simplifyScale(&geometry.vertices[0].position.x,
                                             geometry.vertices.size(), sizeof(Vertex));
    if (cost(crowd, size) < cost(geometry, size)) geometry = std::move(crowd);
}

}  // namespace kiln
