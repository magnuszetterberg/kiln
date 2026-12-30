#pragma once

#include <cstdint>
#include <glm/glm.hpp>

#include "kiln/assets/geometry.h"
#include "kiln/assets/model.h"

namespace kiln {

// Many blades that are placed together, because that is much cheaper than one by one.
struct GrassTuft {
    float height = 0.3f;  // of a blade, in meters
    float width = 0.006f;
    float bend = 0.5f;
    float density = 500.0f;  // blades for each square meter

    uint32_t blades() const;
    // How many tufts there are on each square meter.
    float tufts() const { return density / static_cast<float>(blades()); }
    // Of the circle that the blades grow in. Neighbors overlap, or one could see the circles.
    float radius() const;

    bool operator==(const GrassTuft&) const = default;
};

// Flat strips without a shape, which only grass.glsl can draw. Simpler levels have fewer triangles
// in each blade, and then fewer blades.
Geometry make_grass_tuft(const GrassTuft& tuft);

struct GrassLook {
    float clumping = 0.5f;
    float clump_size = 0.6f;
    float wind = 3.0f;            // meters per second
    float wind_direction = 0.0f;  // degrees around Y, and 0 is along -Z
    glm::vec3 color{0.02f, 0.05f, 0.01f};
    glm::vec3 tip_color{0.12f, 0.2f, 0.04f};
    float dry = 0.05f;
    glm::vec3 dry_color{0.3f, 0.24f, 0.1f};
    float roughness = 0.6f;
    float translucency = 0.5f;
};
// Max_slope is where it grows, in degrees.
TexturedMaterial grass_material(const GrassTuft& tuft, const GrassLook& look, float max_slope);
// The same shape in one bright color, to look at light and shadows.
void make_plain_grass(TexturedMaterial& material);

}  // namespace kiln
