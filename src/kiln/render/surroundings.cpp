#include "kiln/render/surroundings.h"

#include <algorithm>
#include <bit>

namespace kiln {

SurroundingDraws::SurroundingDraws(const std::vector<Surface>& surfaces,
                                   const InstanceList& instances, const std::vector<bool>& shown,
                                   Limits limits)
    : surfaces_(surfaces),
      instances_(instances),
      shown_(shown),
      limits_(limits),
      pairs_(surfaces.size()) {
    for (size_t i = 0; i < surfaces.size(); ++i) pairs_[i].resize(surfaces[i].levels.size() + 1);
}

uint64_t SurroundingDraws::add(glm::vec3 place, uint32_t first_picture) {
    uint64_t vertices = 0;
    const auto add_some = [&](size_t index, uint32_t first, uint32_t count) {
        const Surface& surface = surfaces_[index];
        for (uint32_t instance = first; instance < first + count; ++instance) {
            if (!shown_[instance]) continue;
            const Sphere& sphere = instances_.spheres()[instance];
            const glm::vec3 offset = sphere.center - place;
            const uint32_t faces = faces_that_see(offset, sphere.radius, limits_.smallest);
            if (faces == 0) continue;
            const float away = glm::length(offset) - sphere.radius;
            // Small things keep their shape.
            const float close = std::min(limits_.nearest, 0.1f * sphere.radius);
            const size_t level = level_for(surface.levels, std::max(limits_.error * away, close) /
                                                               instances_.scales()[instance]);
            for (uint32_t face = 0; face < 6; ++face) {
                if (faces >> face & 1)
                    pairs_[index][level].emplace_back(instance, first_picture + face);
            }
            vertices +=
                uint64_t{static_cast<uint32_t>(std::popcount(faces))} *
                (level == 0 ? surface.draw.indexCount : surface.levels[level - 1].index_count);
        }
    };
    for (size_t i = 0; i < surfaces_.size(); ++i) {
        const Surface& surface = surfaces_[i];
        if (surface.clusters.empty()) {
            add_some(i, surface.draw.startInstanceLocation, surface.draw.instanceCount);
        }
        for (const InstanceList::Cluster& cluster : surface.clusters) {
            const float nearest =
                glm::distance(cluster.sphere.center, place) - cluster.sphere.radius;
            if (nearest * limits_.smallest > cluster.largest) continue;
            add_some(i, cluster.first, cluster.count);
        }
    }
    return vertices;
}

void SurroundingDraws::write(std::vector<Draw>& draws, std::vector<uint32_t>& visible) const {
    // The shaders read pairs.
    if (visible.size() % 2 != 0) visible.push_back(0);
    for (size_t i = 0; i < surfaces_.size(); ++i) {
        for (size_t level = 0; level < pairs_[i].size(); ++level) {
            const std::vector<glm::uvec2>& pairs = pairs_[i][level];
            if (pairs.empty()) continue;
            Draw draw = surfaces_[i].draw;
            if (level > 0) {
                draw.indexCount = surfaces_[i].levels[level - 1].index_count;
                draw.startIndexLocation = surfaces_[i].levels[level - 1].first_index;
            }
            draw.startInstanceLocation = static_cast<uint32_t>(visible.size() / 2);
            draw.instanceCount = static_cast<uint32_t>(pairs.size());
            draws.push_back(draw);
            for (const glm::uvec2 pair : pairs) visible.insert(visible.end(), {pair.x, pair.y});
        }
    }
}

}  // namespace kiln
