#include "kiln/render/culling.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_access.hpp>
#include <numbers>

#include "kiln/assets/geometry.h"

namespace kiln {
namespace {

// The edges of what a projection shows (Gribb and Hartmann 2001). There is no plane for the near
// end, because shadow maps must keep what is closer to the light.
std::array<glm::vec4, 5> planes_of(const glm::mat4& m) {
    const glm::mat4 rows = glm::transpose(m);
    std::array<glm::vec4, 5> planes = {rows[3] + rows[0], rows[3] - rows[0], rows[3] + rows[1],
                                       rows[3] - rows[1], rows[2]};
    for (glm::vec4& plane : planes) {
        const float length = glm::length(glm::vec3(plane));
        // A far plane at infinity has no direction, and nothing is behind it.
        plane = length > 1e-12f ? plane / length : glm::vec4(0, 0, 0, 1);
    }
    return planes;
}

}  // namespace

CullView camera_cull_view(const glm::mat4& view_projection, glm::vec3 eye, float pixel_scale) {
    constexpr float kSmallestPixels = 0.5f;
    return {planes_of(view_projection), eye, 0.0f, 0.0f, kSmallestPixels / pixel_scale};
}

glm::vec3 in_steps(glm::vec3 place, float step) {
    // Adding zero makes 0 of -0. They are equal, but would look like a change.
    return glm::round(place / step) * step + 0.0f;
}

CullView shadow_cull_view(const ShadowView& view, glm::vec3 eye, glm::vec3 light) {
    // Shadows thinner than this many texels would only be noise.
    constexpr float kSmallestTexels = 1.5f;
    CullView cull{planes_of(view.view_projection), eye, 0.0f, 0.0f, 0.0f};
    cull.is_shadow = true;
    const bool directional = view.scale.z == 0.0f;
    // In large steps, so that the map is not drawn again whenever the camera moves.
    float step = 0.0f;
    if (directional) {
        cull.smallest = view.scale.x * kSmallestTexels;
        const glm::vec3 across(glm::row(view.view_projection, 0));
        step = 0.25f / glm::length(across);
    } else {
        // The farther away, the larger. A power of two, so that they rarely change their size.
        const float away = std::max(glm::distance(eye, light), view.scale.z);
        step = std::exp2(std::floor(std::log2(away / 8.0f)));
        cull.light = {light, view.scale.z};
    }
    cull.eye = in_steps(eye, step);
    // So nothing has more triangles than what the camera sees. A simple surface is a little inside
    // of the whole one, whose shadow would fall on it.
    cull.eye_error = 0.5f * std::numbers::sqrt3_v<float> * step;
    return cull;
}

bool can_see(const CullView& view, const Sphere& sphere) {
    for (const glm::vec4& plane : view.planes) {
        if (glm::dot(glm::vec3(plane), sphere.center) + plane.w < -sphere.radius) return false;
    }
    const float width = 2.0f * sphere.radius;
    if (width < view.smallest) return false;
    if (view.smallest_by_distance == 0.0f) return true;
    const glm::vec3 offset = sphere.center - view.eye;
    const float limit = width / view.smallest_by_distance;
    return glm::dot(offset, offset) <= limit * limit;
}

bool can_see_any(const CullView& view, const Sphere& all, float largest) {
    const float width = 2.0f * largest;
    if (width < view.smallest) return false;
    if (view.smallest_by_distance > 0.0f) {
        const float nearest = glm::distance(all.center, view.eye) - all.radius;
        if (nearest * view.smallest_by_distance > width) return false;
    }
    return std::all_of(view.planes.begin(), view.planes.end(), [&](const glm::vec4& plane) {
        return glm::dot(glm::vec3(plane), all.center) + plane.w >= -all.radius;
    });
}

uint32_t faces_that_see(glm::vec3 offset, float radius, float smallest) {
    if (radius < smallest * glm::length(offset)) return 0;
    uint32_t faces = 0;
    // The sides of a face are planes at 45 degrees.
    const float reach = radius * std::numbers::sqrt2_v<float>;
    for (int axis = 0; axis < 3; ++axis) {
        const float aside =
            std::max(std::abs(offset[(axis + 1) % 3]), std::abs(offset[(axis + 2) % 3]));
        if (offset[axis] + reach > aside) faces |= 1u << (axis * 2);
        if (-offset[axis] + reach > aside) faces |= 2u << (axis * 2);
    }
    return faces;
}

uint32_t faces_that_see(const Bounds& box) {
    // How far even the nearest part of the box is to the side.
    const glm::vec3 aside = glm::max(glm::max(box.low, -box.high), glm::vec3(0.0f));
    uint32_t faces = 0;
    for (int axis = 0; axis < 3; ++axis) {
        const float least = std::max(aside[(axis + 1) % 3], aside[(axis + 2) % 3]);
        if (box.high[axis] >= least) faces |= 1u << (axis * 2);
        if (-box.low[axis] >= least) faces |= 2u << (axis * 2);
    }
    return faces;
}

size_t level_for(std::span<const MeshLevel> levels, float allowed) {
    size_t level = 0;
    while (level < levels.size() && levels[level].error < allowed) ++level;
    return level;
}

uint32_t first_error_code(std::span<const MeshLevel> levels) {
    return levels.empty() ? 0 : slide_code(levels.front().error);
}

}  // namespace kiln
