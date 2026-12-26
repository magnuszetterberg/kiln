// Finds the lights that can reach a surface. Must match light_grid.h. Include after frame.glsl.
layout(set = 0, binding = 15, std430) readonly buffer LightSets { uint light_sets[]; };

const uint kLightTileSize = 32;
const uint kLightShells = 64;

struct LightLookup {
    uint tile;  // where the sets of this surface start
    uint shell;
    uint words;
};

LightLookup find_lights(vec2 pixel, vec3 position) {
    const uint words = max((frame.light_count + 31) / 32, 1);
    const uvec2 tiles = (uvec2(frame.target_size) + kLightTileSize - 1) / kLightTileSize;
    const uvec2 tile = min(uvec2(pixel) / kLightTileSize, tiles - 1);
    const float away = max(distance(position, frame.camera_position.xyz), 1.0);
    const uint shell = min(uint(log2(away) * 5.0), kLightShells - 1);
    return LightLookup((tile.y * tiles.x + tile.x) * words, (tiles.x * tiles.y + shell) * words,
                       words);
}

// One bit for each of 32 lights.
uint lights_in_word(LightLookup lookup, uint word) {
    return light_sets[lookup.tile + word] & light_sets[lookup.shell + word];
}
