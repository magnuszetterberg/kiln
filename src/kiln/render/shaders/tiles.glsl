// Finds what can be near a surface, such as lights. Must match light_grid.h. Include after frame.glsl.
const uint kLightTileSize = 32;
const uint kLightShells = 64;

struct TileLookup {
    uint tile;  // where the sets of this surface start
    uint shell;
    uint words;
};

TileLookup find_tile(uint count, vec2 pixel, vec3 position) {
    const uint words = max((count + 31) / 32, 1);
    const uvec2 tiles = (uvec2(frame.target_size) + kLightTileSize - 1) / kLightTileSize;
    const uvec2 tile = min(uvec2(pixel) / kLightTileSize, tiles - 1);
    const float away = max(distance(position, frame.camera_position.xyz), 1.0);
    const uint shell = min(uint(log2(away) * 5.0), kLightShells - 1);
    return TileLookup((tile.y * tiles.x + tile.x) * words, (tiles.x * tiles.y + shell) * words,
                      words);
}
