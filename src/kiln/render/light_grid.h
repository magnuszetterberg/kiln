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

// Lamps in the same place, such as the bright middle of a flashlight and the wide cone around it,
// or directional lights from the same direction. The same things are in the way of all of them, so
// shaders look at the shadows of only one.
struct LightOrder {
    std::vector<uint32_t> lights;  // index into the lights of the scene. Groups are side by side
    // For the first light of each group, how many of those that follow belong to it. 0 for them.
    std::vector<uint32_t> followers;
};
// Has_shadow tells for each light whether it has shadow maps. In a group, the light with the
// narrowest cone comes first, because its map is the finest. Of directional ones, it is the
// brightest.
LightOrder group_lights(const std::vector<RenderScene::LightSource>& lights,
                        const std::vector<bool>& has_shadow);

// Spheres with an infinite radius are everywhere, and those with a negative one are nowhere.
// Projection_scale is how much of half the picture a meter covers at a distance of one meter.
LightGrid build_sphere_grid(const std::vector<Sphere>& spheres, const glm::mat4& camera_world,
                            glm::vec2 projection_scale, glm::uvec2 size);
// The bits are for places in the order. Only the first light of a group has one, for all of them.
LightGrid build_light_grid(const std::vector<RenderScene::LightSource>& lights,
                           const LightOrder& order, const glm::mat4& camera_world,
                           glm::vec2 projection_scale, glm::uvec2 size);

}  // namespace kiln
