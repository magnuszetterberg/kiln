// Water with waves. Include after frame.glsl. Must match GpuWater in water.cpp.
const uint kWaveSizes = 4;
const uint kVarianceLevels = 9;

struct Water {
    mat4 place;           // of its middle, turned around Y only
    vec4 half_size;       // along X and Z, the height of usual waves, and choppiness
    vec4 color_clarity;
    vec4 tiles;           // width of the tile of each size of waves
    vec4 grid;            // middle of the grid of triangles along X and Z, distance between the lines
                          // there, and how much it grows with every line
    vec4 past_place;      // how the middle moved since the last picture. w: foam
    vec4 light;           // from lamps that reach everything, onto the surface
    vec4 sun;             // toward the brightest of them
    vec4 breaking;        // how many times the usual amount waves push together to break, 1 divided by
                          // that amount, and the share of the sea where they do
    vec4 ripples;         // corner of their map on the water, and 1 divided by its width, or 0
    vec4 variance[kVarianceLevels];  // of the slopes of waves that a level of the images has lost,
                                     // for each size
};

layout(set = 0, binding = 30, std430) readonly buffer Waters { Water waters[]; };
layout(set = 0, binding = 32) uniform texture2DArray wave_offsets;
layout(set = 0, binding = 33) uniform texture2DArray wave_slopes;
layout(set = 0, binding = 34) uniform texture2DArray wave_foam;
layout(set = 0, binding = 35) uniform texture2DArray past_offsets;
layout(set = 0, binding = 36) uniform texture2D foam_lace;
layout(set = 0, binding = 131) uniform sampler wave_sampler;

// The coordinates of a place on the tile of a size.
vec2 on_wave_tile(Water water, uint size, vec2 place) {
    const float angle = 0.65 * float(size);
    const vec2 turn = vec2(cos(angle), sin(angle));
    return vec2(dot(turn, place), dot(vec2(-turn.y, turn.x), place)) / water.tiles[size];
}

float wave_freedom(Water water, vec2 place) {
    const vec2 inside = water.half_size.xy - abs(place);
    return clamp(min(inside.x, inside.y) / (4.0 * water.half_size.z + 0.01), 0.0, 1.0);
}

// How far the waves move a place, where details smaller than this many meters are left out.
vec3 wave_offset(Water water, uint index, vec2 place, float detail, texture2DArray images) {
    vec3 offset = vec3(0.0);
    const float texels = float(textureSize(images, 0).x);
    for (uint size = 0; size < kWaveSizes; ++size) {
        const float level = log2(max(detail * texels / water.tiles[size], 1.0));
        if (level > 7.0) continue;
        const vec3 uv = vec3(on_wave_tile(water, size, place), float(index * kWaveSizes + size));
        offset += textureLod(sampler2DArray(images, wave_sampler), uv, level).xyz *
                  (1.0 - smoothstep(5.0, 7.0, level));
    }
    offset.xz *= water.half_size.w * wave_freedom(water, place);
    return offset;
}
