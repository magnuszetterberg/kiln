#pragma once

#include <glm/glm.hpp>

#include "kiln/scene/components.h"

namespace kiln {

// Light from the sun and the moon at one time of a day.
struct Daylight {
    glm::vec3 to_sun{0.0f, 1.0f, 0.0f};
    glm::vec3 to_moon{0.0f, -1.0f, 0.0f};  // always full, so on the other side
    // Before the air, on a surface that faces it.
    glm::vec3 sunlight{0.0f};
    glm::vec3 moonlight{0.0f};
    // The same on the ground, without clouds. Black below the horizon.
    glm::vec3 sun_on_ground{0.0f};
    glm::vec3 moon_on_ground{0.0f};
};

Daylight daylight(const Atmosphere& atmosphere);

// The share of light that comes through all air above a place on the ground, from a direction.
// Haze multiplies the dust in it. Must match air.glsl.
glm::vec3 light_through_air(glm::vec3 to_light, float haze);

}  // namespace kiln
