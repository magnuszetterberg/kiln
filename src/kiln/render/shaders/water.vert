#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#include "water.glsl"

// A part of a grid whose lines are close together near the camera, and farther apart far away.

// The water, and which part along X and Z.
layout(set = 0, binding = 31, std430) readonly buffer Parts { uint parts[]; };

invariant gl_Position;  // for two passes that have to agree
layout(location = 0) out vec2 out_place;  // on calm water, relative to its middle
layout(location = 1) flat out uint out_water;
layout(location = 2) out vec4 out_clip;
layout(location = 3) out vec4 out_past_clip;
layout(location = 4) out float out_height;

const int kPartLines = 33;
const int kParts = 16;

// Where a line is, relative to the middle of the grid, and how far it is from the next.
vec2 line_place(Water water, int line) {
    const float number = abs(float(line));
    const float growth = water.grid.w;
    const float away = growth > 1e-4 ? (exp(growth * number) - 1.0) / growth : number;
    return vec2(sign(float(line)) * away, exp(growth * number)) * water.grid.z;
}

void main() {
    const uint part = parts[gl_InstanceIndex];
    const uint index = part >> 16;
    const Water water = waters[index];
    const ivec2 corner = ivec2(part & 255u, (part >> 8) & 255u) * (kPartLines - 1);
    const ivec2 line = corner + ivec2(gl_VertexIndex % kPartLines, gl_VertexIndex / kPartLines) -
                       kParts * (kPartLines - 1) / 2;
    const vec2 x = line_place(water, line.x);
    const vec2 z = line_place(water, line.y);
    const vec2 place = clamp(water.grid.xy + vec2(x.x, z.x), -water.half_size.xy, water.half_size.xy);
    const float detail = 1.5 * max(x.y, z.y);
    const vec3 offset = wave_offset(water, index, place, detail, wave_offsets);
    const vec3 past = wave_offset(water, index, place, detail, past_offsets);
    const vec4 now = water.place * vec4(vec3(place.x, 0.0, place.y) + offset, 1.0);
    const vec4 before = water.place * vec4(vec3(place.x, 0.0, place.y) + past, 1.0) -
                        vec4(water.past_place.xyz, 0.0);
    out_place = place;
    out_water = index;
    out_height = offset.y;
    out_clip = frame.view_projection * now;
    out_past_clip = frame.previous_view_projection * before;
    gl_Position = out_clip;
}
