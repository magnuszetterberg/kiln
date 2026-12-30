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

std::vector<SurroundingDraws::Seen> SurroundingDraws::seen_from(const Bounds& box) const {
    std::vector<Seen> seen;
    const auto can_see = [&](const Sphere& sphere, float largest) {
        const glm::vec3 nearest = glm::clamp(sphere.center, box.low, box.high);
        const float away = glm::distance(sphere.center, nearest) - sphere.radius;
        return away * limits_.smallest <= largest;
    };
    for (size_t i = 0; i < surfaces_.size(); ++i) {
        const Surface& surface = surfaces_[i];
        if (surface.copies != nullptr) {
            for (const Copies::Group& group : surface.copies->groups) {
                if (!can_see(group.sphere, group.largest)) continue;
                for (uint32_t k = group.first; k < group.first + group.count; ++k) {
                    const CopyStore::Shown& copy = surface.copies->all[k];
                    if (!can_see(copy.sphere, copy.sphere.radius)) continue;
                    seen.push_back({i, copy.entry, copy.sphere, copy.scale});
                }
            }
            continue;
        }
        const uint32_t first = surface.draw.startInstanceLocation;
        for (uint32_t k = first; k < first + surface.draw.instanceCount; ++k) {
            const Sphere& sphere = instances_.spheres()[k];
            if (!shown_[k] || !can_see(sphere, sphere.radius)) continue;
            seen.push_back({i, {k, 0}, sphere, instances_.scales()[k]});
        }
    }
    return seen;
}

uint64_t SurroundingDraws::add(glm::vec3 place, const std::vector<Seen>& around,
                               uint32_t first_picture) {
    uint64_t vertices = 0;
    const auto add_one = [&](size_t index, CopyStore::Entry entry, const Sphere& sphere,
                             float scale) {
        const Surface& surface = surfaces_[index];
        const glm::vec3 offset = sphere.center - place;
        uint32_t faces = faces_that_see(offset, sphere.radius, limits_.smallest);
        float away = glm::length(offset) - sphere.radius;
        if (surface.box != nullptr) {
            const Bounds box{surface.box->low - place, surface.box->high - place};
            faces &= faces_that_see(box);
            away = glm::length(glm::max(glm::max(box.low, -box.high), glm::vec3(0.0f)));
        }
        if (faces == 0) return;
        // Small things keep their shape. In something huge, such as the planet that everything
        // stands on, nobody knows how far its surface is.
        constexpr float kHuge = 2e-4f;
        const float close =
            std::max(std::min(limits_.nearest, 0.1f * sphere.radius), kHuge * sphere.radius);
        const size_t level =
            level_for(surface.levels, std::max(limits_.error * away, close) / scale);
        const uint32_t count =
            level == 0 ? surface.draw.indexCount : surface.levels[level - 1].index_count;
        const auto see = [&](std::vector<glm::uvec3>& seen, uint32_t by, uint32_t indices) {
            for (uint32_t face = 0; face < 6; ++face) {
                if (by >> face & 1)
                    seen.emplace_back(entry.index, entry.field, first_picture + face);
            }
            vertices += uint64_t{static_cast<uint32_t>(std::popcount(by))} * indices;
        };
        // Something large that is all around, such as a building or a planet, is in every picture,
        // but only a small part of it.
        if (!surface.parts || count < 2 * kMeshPart || std::popcount(faces) == 1) {
            see(seen_[index][level], faces, count);
            return;
        }
        InParts& all = in_parts_[{index, level, entry.index}];
        if (all.boxes.empty()) {
            all.parts = surface.parts(level);
            for (const MeshPart& part : all.parts) {
                const glm::mat4& world = instances_.instances()[entry.index].world;
                all.boxes.push_back(extent_of(part.bounds, world, surface.reach).bounds);
            }
            all.seen.resize(all.boxes.size());
        }
        for (size_t i = 0; i < all.boxes.size(); ++i) {
            const Bounds box{all.boxes[i].low - place, all.boxes[i].high - place};
            see(all.seen[i], faces & faces_that_see(box), all.parts[i].count);
        }
    };
    for (const Seen& one : around) {
        // Nearly all are too small, so this has to be fast.
        const glm::vec3 offset = one.sphere.center - place;
        const float least = limits_.smallest * limits_.smallest * glm::dot(offset, offset);
        if (one.sphere.radius * one.sphere.radius < least) continue;
        add_one(one.surface, one.entry, one.sphere, one.scale);
    }
    return vertices;
}

void SurroundingDraws::write(std::vector<Draw>& draws, std::vector<uint32_t>& visible) const {
    while (visible.size() % 3 != 0) visible.push_back(0);
    const auto add_draw = [&](Draw draw, const std::vector<glm::uvec3>& seen) {
        draw.startInstanceLocation = static_cast<uint32_t>(visible.size() / 3);
        draw.instanceCount = static_cast<uint32_t>(seen.size());
        draws.push_back(draw);
        for (const glm::uvec3 one : seen) visible.insert(visible.end(), {one.x, one.y, one.z});
    };
    for (size_t i = 0; i < surfaces_.size(); ++i) {
        for (size_t level = 0; level < seen_[i].size(); ++level) {
            const std::vector<glm::uvec3>& seen = seen_[i][level];
            if (seen.empty()) continue;
            Draw draw = surfaces_[i].draw;
            if (level > 0) {
                draw.indexCount = surfaces_[i].levels[level - 1].index_count;
                draw.startIndexLocation = surfaces_[i].levels[level - 1].first_index;
            }
            add_draw(draw, seen);
        }
    }
    for (const auto& [key, all] : in_parts_) {
        const Surface& surface = surfaces_[key[0]];
        Draw draw = surface.draw;
        if (key[1] > 0) {
            draw.indexCount = surface.levels[key[1] - 1].index_count;
            draw.startIndexLocation = surface.levels[key[1] - 1].first_index;
        }
        const uint32_t start = draw.startIndexLocation;
        for (size_t i = 0; i < all.parts.size(); ++i) {
            if (all.seen[i].empty()) continue;
            draw.startIndexLocation = start + all.parts[i].first;
            draw.indexCount = all.parts[i].count;
            add_draw(draw, all.seen[i]);
        }
    }
}

}  // namespace kiln
