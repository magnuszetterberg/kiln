#pragma once

#include <array>
#include <glm/glm.hpp>

#include "kiln/render/shadows.h"

namespace kiln {

struct Sphere {
    glm::vec3 center{0.0f};
    float radius = 0.0f;
};

// What a camera or a shadow map can see.
struct CullView {
    // Left, right, bottom, top, and far. A point is inside if it is in front of all.
    std::array<glm::vec4, 5> planes{};
    glm::vec3 eye{0.0f};
    // Smaller things cannot be seen, in meters plus meters per meter of distance to the eye.
    float smallest = 0.0f;
    float smallest_by_distance = 0.0f;
};

// Pixel_scale is how many pixels a meter covers at a distance of one meter.
CullView camera_cull_view(const glm::mat4& view_projection, glm::vec3 eye, float pixel_scale);
CullView shadow_cull_view(const ShadowView& view);

// May be true for something just outside, but never false for something inside.
bool can_see(const CullView& view, const Sphere& sphere);

}  // namespace kiln
