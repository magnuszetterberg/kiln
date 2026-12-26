#include "kiln/render/light_grid.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "kiln/render/culling.h"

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

LightGrid build_light_grid(const std::vector<RenderScene::LightSource>& lights,
                           const glm::mat4& camera_world, glm::vec2 projection_scale,
                           glm::uvec2 size) {
    std::vector<Sphere> spheres;
    spheres.reserve(lights.size());
    for (const RenderScene::LightSource& source : lights) {
        spheres.push_back(source.light.type == LightType::kDirectional
                              ? Sphere{glm::vec3(0.0f), INFINITY}
                              : reach_of(source));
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
