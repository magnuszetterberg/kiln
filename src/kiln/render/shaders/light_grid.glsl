// Finds the lights that can reach a surface. Include after frame.glsl.
#include "tiles.glsl"
layout(set = 0, binding = 15, std430) readonly buffer LightSets { uint light_sets[]; };

TileLookup find_lights(vec2 pixel, vec3 position) {
    return find_tile(frame.light_count, pixel, position);
}

// One bit for each of 32 lights.
uint lights_in_word(TileLookup lookup, uint word) {
    return light_sets[lookup.tile + word] & light_sets[lookup.shell + word];
}
