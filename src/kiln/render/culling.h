#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <span>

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
    // Decides how simple meshes are, and which copies are left out in the distance. For the sun it
    // is only near the camera, which is never farther from it than this many meters.
    glm::vec3 eye{0.0f};
    float eye_error = 0.0f;
    // Smaller things cannot be seen, in meters plus meters per meter of distance to the eye.
    float smallest = 0.0f;
    float smallest_by_distance = 0.0f;
    // Shadow maps are kept, so distance limits only follow the camera in steps in them.
    bool is_shadow = false;
    // For the shadow map of a lamp, where it is and how far it reaches.
    Sphere light{glm::vec3(0.0f), INFINITY};
};

// Pixel_scale is how many pixels a meter covers at a distance of one meter.
CullView camera_cull_view(const glm::mat4& view_projection, glm::vec3 eye, float pixel_scale);
// Eye is the place of the camera. Light is that of the light, which does not matter for the sun.
CullView shadow_cull_view(const ShadowView& view, glm::vec3 eye, glm::vec3 light);
// The nearest place on a grid with this step.
glm::vec3 in_steps(glm::vec3 place, float step);

// May be true for something just outside, but never false for something inside.
bool can_see(const CullView& view, const Sphere& sphere);
// The same for a group of spheres in a larger one. The largest of them has this radius.
bool can_see_any(const CullView& view, const Sphere& all, float largest);

// One bit for each of the six sides of a cube around a point that a sphere may be on. Must match
// cube_project in cube.glsl. Offset is from the point to the sphere. Spheres whose radius is less
// than this share of the distance are left out.
uint32_t faces_that_see(glm::vec3 offset, float radius, float smallest);
// The same for a box, with the point at 0.
uint32_t faces_that_see(const Bounds& box);

// A simpler version of a mesh.
struct MeshLevel {
    uint32_t index_count;
    uint32_t first_index;
    float error;  // how far it is from the whole mesh, before scaling
};
// The code of the error of the first of these, see slide_code(), or 0 without any.
uint32_t first_error_code(std::span<const MeshLevel> levels);
// Some triangles of a level that are close to each other.
struct MeshPart {
    Bounds bounds;
    uint32_t first = 0;  // of its indices, counted from the first of the level
    uint32_t count = 0;
};
// How many levels simpler than the whole mesh something may be when this error does not show.
size_t level_for(std::span<const MeshLevel> levels, float allowed);

}  // namespace kiln
