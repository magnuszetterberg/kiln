#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

#include "kiln/render/culling.h"
#include "kiln/render/render_scene.h"

namespace kiln {

// Must match tiles.glsl.
inline constexpr uint32_t kLightTileSize = 32;  // in pixels
inline constexpr uint32_t kLightShells = 64;

// Which lights can reach what is seen through each tile of the screen, and what is in each shell of
// distances from the camera. A surface only needs the lights that are in both of its sets.
struct LightGrid {
    glm::uvec2 tiles{0};
    uint32_t words = 0;  // per set, with a bit for each light
    // First the sets of the tiles, row by row, then those of the shells.
    std::vector<uint32_t> bits;
};

// The shell that holds a distance from the camera in meters.
uint32_t light_shell(float distance);

// Spheres with an infinite radius are everywhere. Projection_scale is how much of half the picture
// a meter covers at a distance of one meter.
LightGrid build_sphere_grid(const std::vector<Sphere>& spheres, const glm::mat4& camera_world,
                            glm::vec2 projection_scale, glm::uvec2 size);
LightGrid build_light_grid(const std::vector<RenderScene::LightSource>& lights,
                           const glm::mat4& camera_world, glm::vec2 projection_scale,
                           glm::uvec2 size);

}  // namespace kiln
