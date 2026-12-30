#include "kiln/render/light_grid.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <tuple>

#include "kiln/render/culling.h"
#include "kiln/render/shadows.h"

namespace kiln {
namespace {

// Holds everything that a light reaches.
Sphere reach_of(const RenderScene::LightSource& source) {
    const float range = source.light.range;
    const float angle = glm::radians(source.light.outer_angle);
    if (source.light.type != LightType::kSpot || angle > glm::radians(45.0f)) {
        return {source.position, range};
    }
    // Through the tip of the cone and the edge of its base.
    const float radius = range / (2.0f * std::cos(angle));
    return {source.position + source.direction * radius, radius};
}

bool is_dark(const Light& light) {
    return light.color * light.intensity == glm::vec3(0.0f);
}

float cone_of(const Light& light) {
    return light.type == LightType::kSpot ? light.outer_angle : 180.0f;
}

struct Span {
    float low;
    float high;
};

// Where a sphere is on one axis of the picture, from -1 to 1 for what can be seen.
Span project(float side, float ahead, float radius, float scale) {
    constexpr float kRightAngle = std::numbers::pi_v<float> * 0.5f;
    const float distance = std::hypot(side, ahead);
    if (distance <= radius) return {-INFINITY, INFINITY};
    const float middle = std::atan2(side, ahead);
    const float spread = std::asin(radius / distance);
    const float low = middle - spread;
    const float high = middle + spread;
    // What reaches behind the camera has no edge on that side.
    return {low <= -kRightAngle ? -INFINITY : std::tan(std::min(low, kRightAngle)) * scale,
            high >= kRightAngle ? INFINITY : std::tan(std::max(high, -kRightAngle)) * scale};
}

// The tiles that a span covers, from the first to the one after the last.
glm::uvec2 cover(Span span, uint32_t pixels, uint32_t tiles) {
    const float half = 0.5f * static_cast<float>(pixels);
    const float size = static_cast<float>(kLightTileSize);
    // Antialiasing moves the picture by up to half a pixel.
    const float low = std::floor((half + span.low * half - 1.0f) / size);
    const float high = std::floor((half + span.high * half + 1.0f) / size) + 1.0f;
    const float limit = static_cast<float>(tiles);
    return {static_cast<uint32_t>(std::clamp(low, 0.0f, limit)),
            static_cast<uint32_t>(std::clamp(high, 0.0f, limit))};
}

}  // namespace

uint32_t light_shell(float distance) {
    // Five for every doubling, and one for the first meter.
    const float shell = std::log2(std::max(distance, 1.0f)) * 5.0f;
    return std::min(static_cast<uint32_t>(shell), kLightShells - 1);
}

LightOrder group_lights(const std::vector<RenderScene::LightSource>& lights,
                        const std::vector<bool>& has_shadow) {
    std::vector<std::vector<uint32_t>> groups;
    // Lamps that hang on the same entity are in exactly the same place.
    std::map<std::tuple<float, float, float, bool>, size_t> known;
    const std::vector<uint32_t> shared = share_directions(lights);
    const auto first = [&](uint32_t i) { return shared[i] == i; };
    std::map<uint32_t, size_t> with_direction;
    for (uint32_t i = 0; i < lights.size(); ++i) {
        const auto& [light, position, direction, side, in_sky] = lights[i];
        if (light.type == LightType::kDirectional && has_shadow[i]) {
            const auto [found, is_new] = with_direction.try_emplace(shared[i], groups.size());
            if (!is_new) {
                groups[found->second].push_back(i);
                continue;
            }
        }
        const bool lamp = light.type == LightType::kPoint || light.type == LightType::kSpot;
        if (lamp && !is_dark(light)) {
            const auto [found, is_new] = known.try_emplace(
                {position.x, position.y, position.z, has_shadow[i]}, groups.size());
            if (!is_new) {
                groups[found->second].push_back(i);
                continue;
            }
        }
        groups.push_back({i});
    }
    LightOrder order;
    for (std::vector<uint32_t>& group : groups) {
        std::stable_sort(group.begin(), group.end(), [&](uint32_t a, uint32_t b) {
            const float cones[] = {cone_of(lights[a].light), cone_of(lights[b].light)};
            return cones[0] != cones[1] ? cones[0] < cones[1] : first(a) && !first(b);
        });
        order.lights.insert(order.lights.end(), group.begin(), group.end());
        order.followers.push_back(static_cast<uint32_t>(group.size()) - 1);
        order.followers.resize(order.lights.size(), 0);
    }
    return order;
}

LightGrid build_light_grid(const std::vector<RenderScene::LightSource>& lights,
                           const LightOrder& order, const glm::mat4& camera_world,
                           glm::vec2 projection_scale, glm::uvec2 size) {
    constexpr Sphere kNowhere{glm::vec3(0.0f), -1.0f};
    std::vector<Sphere> spheres(order.lights.size(), kNowhere);
    for (size_t first = 0; first < spheres.size(); first += order.followers[first] + 1) {
        const RenderScene::LightSource& source = lights[order.lights[first]];
        if (is_dark(source.light)) continue;
        if (source.light.type == LightType::kDirectional) {
            spheres[first] = {glm::vec3(0.0f), INFINITY};
            continue;
        }
        Sphere& all = spheres[first];
        all = reach_of(source);
        for (size_t i = first + 1; i <= first + order.followers[first]; ++i) {
            const Sphere other = reach_of(lights[order.lights[i]]);
            const float apart = glm::distance(all.center, other.center);
            if (apart + other.radius <= all.radius) continue;
            if (apart + all.radius <= other.radius) {
                all = other;
                continue;
            }
            const float radius = 0.5f * (apart + all.radius + other.radius);
            all.center += (other.center - all.center) * ((radius - all.radius) / apart);
            all.radius = radius;
        }
    }
    return build_sphere_grid(spheres, camera_world, projection_scale, size);
}

LightGrid build_sphere_grid(const std::vector<Sphere>& spheres, const glm::mat4& camera_world,
                            glm::vec2 projection_scale, glm::uvec2 size) {
    LightGrid grid;
    grid.tiles = (size + kLightTileSize - 1u) / kLightTileSize;
    grid.words = std::max<uint32_t>((static_cast<uint32_t>(spheres.size()) + 31) / 32, 1);
    const size_t tile_count = size_t{grid.tiles.x} * grid.tiles.y;
    grid.bits.assign((tile_count + kLightShells) * grid.words, 0);
    const glm::mat4 view = glm::inverse(camera_world);
    for (size_t i = 0; i < spheres.size(); ++i) {
        const uint32_t bit = 1u << (i % 32);
        const auto add = [&](size_t set) { grid.bits[set * grid.words + i / 32] |= bit; };
        glm::uvec2 columns(0, grid.tiles.x);
        glm::uvec2 rows(0, grid.tiles.y);
        glm::uvec2 shells(0, kLightShells);
        const Sphere& sphere = spheres[i];
        if (sphere.radius < 0.0f) continue;
        if (std::isfinite(sphere.radius)) {
            const glm::vec3 center(view * glm::vec4(sphere.center, 1.0f));
            columns = cover(project(center.x, -center.z, sphere.radius, projection_scale.x), size.x,
                            grid.tiles.x);
            // Rows count downward.
            rows = cover(project(-center.y, -center.z, sphere.radius, projection_scale.y), size.y,
                         grid.tiles.y);
            const float distance = glm::length(center);
            // A little more, because the GPU may round differently.
            shells = {light_shell((distance - sphere.radius) * 0.999f),
                      light_shell((distance + sphere.radius) * 1.001f) + 1};
        }
        for (uint32_t y = rows.x; y < rows.y; ++y) {
            for (uint32_t x = columns.x; x < columns.y; ++x) add(size_t{y} * grid.tiles.x + x);
        }
        for (uint32_t shell = shells.x; shell < shells.y; ++shell) add(tile_count + shell);
    }
    return grid;
}

}  // namespace kiln
