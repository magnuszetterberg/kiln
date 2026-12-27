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
      seen_(surfaces.size()) {
    for (size_t i = 0; i < surfaces.size(); ++i) seen_[i].resize(surfaces[i].levels.size() + 1);
}

uint64_t SurroundingDraws::add(glm::vec3 place, uint32_t first_picture) {
    uint64_t vertices = 0;
    const auto add_one = [&](size_t index, CopyStore::Entry entry, const Sphere& sphere,
                             float scale) {
        const Surface& surface = surfaces_[index];
        const glm::vec3 offset = sphere.center - place;
        const uint32_t faces = faces_that_see(offset, sphere.radius, limits_.smallest);
        if (faces == 0) return;
        const float away = glm::length(offset) - sphere.radius;
        // Small things keep their shape. In something huge, such as the planet that everything
        // stands on, nobody knows how far its surface is.
        constexpr float kHuge = 2e-4f;
        const float close =
            std::max(std::min(limits_.nearest, 0.1f * sphere.radius), kHuge * sphere.radius);
        const size_t level =
            level_for(surface.levels, std::max(limits_.error * away, close) / scale);
        for (uint32_t face = 0; face < 6; ++face) {
            if (faces >> face & 1) {
                seen_[index][level].emplace_back(entry.index, entry.field, first_picture + face);
            }
        }
        vertices += uint64_t{static_cast<uint32_t>(std::popcount(faces))} *
                    (level == 0 ? surface.draw.indexCount : surface.levels[level - 1].index_count);
    };
    for (size_t i = 0; i < surfaces_.size(); ++i) {
        const Surface& surface = surfaces_[i];
        if (surface.copies != nullptr) {
            for (const Copies::Group& group : surface.copies->groups) {
                const float nearest =
                    glm::distance(group.sphere.center, place) - group.sphere.radius;
                if (nearest * limits_.smallest > group.largest) continue;
                for (uint32_t k = group.first; k < group.first + group.count; ++k) {
                    const CopyStore::Shown& copy = surface.copies->all[k];
                    add_one(i, copy.entry, copy.sphere, copy.scale);
                }
            }
            continue;
        }
        const uint32_t first = surface.draw.startInstanceLocation;
        for (uint32_t k = first; k < first + surface.draw.instanceCount; ++k) {
            if (shown_[k]) add_one(i, {k, 0}, instances_.spheres()[k], instances_.scales()[k]);
        }
    }
    return vertices;
}

void SurroundingDraws::write(std::vector<Draw>& draws, std::vector<uint32_t>& visible) const {
    while (visible.size() % 3 != 0) visible.push_back(0);
    for (size_t i = 0; i < surfaces_.size(); ++i) {
        for (size_t level = 0; level < seen_[i].size(); ++level) {
            const std::vector<glm::uvec3>& seen = seen_[i][level];
            if (seen.empty()) continue;
            Draw draw = surfaces_[i].draw;
            if (level > 0) {
                draw.indexCount = surfaces_[i].levels[level - 1].index_count;
                draw.startIndexLocation = surfaces_[i].levels[level - 1].first_index;
            }
            draw.startInstanceLocation = static_cast<uint32_t>(visible.size() / 3);
            draw.instanceCount = static_cast<uint32_t>(seen.size());
            draws.push_back(draw);
            for (const glm::uvec3 one : seen) visible.insert(visible.end(), {one.x, one.y, one.z});
        }
    }
}

}  // namespace kiln
