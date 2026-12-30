#include "kiln/render/regions.h"

#include <algorithm>
#include <cstdint>

#include "kiln/render/instance_list.h"

namespace kiln {
namespace {

// With so many, a region is split even if all of it has the same level, because some of it may be
// out of the view, or hidden.
constexpr uint32_t kMany = 3 * 8192;
// The GPU rounds in another way. A vertex that has not fully arrived would open a crack.
constexpr float kRounding = 0.998f;

}  // namespace

bool find_regions(const MeshRange& mesh, const glm::mat4& world, float reach,
                  const RegionView& from, std::vector<ShownRegion>& found) {
    found.clear();
    if (mesh.geometry == nullptr) return false;
    const Geometry& geometry = *mesh.geometry;
    // Without a small region, there would be a hole in the surface.
    CullView view = from.view;
    view.smallest = view.smallest_by_distance = 0.0f;
    const size_t across = geometry.levels.size() + 1;
    const auto first_index = [&](size_t level) {
        return level == 0 ? mesh.first_index : mesh.levels[level - 1].first_index;
    };
    const auto region = [&](uint32_t number, size_t level) -> const Geometry::RegionLevel& {
        return geometry.region_levels[number * across + mesh.missing + level];
    };
    const auto extent = [&](const Geometry::RegionLevel& one) {
        return extent_of({one.low, one.high}, world, reach);
    };
    for (uint32_t number = 0; number < geometry.regions.size();) {
        const uint32_t end = geometry.regions[number].end;
        const bool is_leaf = end == number + 1;
        // Everything that its vertices can slide to is in the box of the simplest level.
        const Extent whole = extent(region(number, mesh.levels.size()));
        const auto allowed = [&](const Sphere& sphere, float side) {
            const float away = glm::distance(sphere.center, from.view.eye) + from.view.eye_error +
                               side * sphere.radius;
            return from.per_meter * away / whole.scale;
        };
        // From coarse to fine, because the boxes get smaller.
        size_t level = level_for(mesh.levels, allowed(whole.sphere, 1.0f) / kRounding);
        const auto fits = [&](size_t one) {
            const float most = allowed(extent(region(number, one)).sphere, -1.0f) * kRounding;
            return mesh.levels[one - 1].error <= most;
        };
        const size_t simplest = level;
        while (level > 0 && !fits(level)) --level;
        const size_t reached =
            level_for(mesh.levels, allowed(whole.sphere, 1.0f) / (kSlideStart * kRounding));
        const Sphere sphere =
            extent(region(number, std::min(reached + 1, mesh.levels.size()))).sphere;
        const Geometry::RegionLevel& shown = region(number, level);
        if (shown.count == 0 && is_leaf) {
            ++number;
            continue;
        }
        if (!can_see(view, sphere) || (from.test && !from.test(sphere))) {
            number = end;
            continue;
        }
        const bool is_enough =
            is_leaf || shown.count <= kFewIndices || (level == simplest && shown.count <= kMany);
        if (!is_enough) {
            ++number;
            continue;
        }
        if (number == 0) return false;
        if (shown.count > 0) {
            found.push_back({first_index(level) + shown.first, shown.count,
                             static_cast<uint8_t>(level), reached > level, sphere,
                             glm::distance(sphere.center, from.view.eye) - sphere.radius});
        }
        number = end;
    }
    // A shadow map keeps what is in it, and that of a whole mesh does not change with every step of
    // the camera.
    if (!from.view.is_shadow || found.empty()) return true;
    uint64_t indices = 0;
    bool is_same = true;
    for (const ShownRegion& one : found) {
        indices += one.index_count;
        is_same &= one.level == found[0].level;
    }
    return !is_same || indices < region(0, found[0].level).count / 2;
}

}  // namespace kiln
