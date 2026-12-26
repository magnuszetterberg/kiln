#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#define PROBE_LIST
#include "probe_layout.glsl"

// Covers the old pictures of the probes that are about to take new ones.
layout(push_constant) uniform Capture {
    vec2 target_size;
} capture;

void main() {
    const vec2 tile = vec2(kFaceSize * 6, kFaceSize);
    const vec2 corner = vec2(uvec2(0x32, 0x2C) >> gl_VertexIndex & 1u);
    const uint probe = probe_list[gl_InstanceIndex];
    const vec2 pixel = (vec2(probe_tile(probe, ivec2(1))) + corner) * tile;
    const vec2 clip = pixel / capture.target_size * 2.0 - 1.0;
    gl_Position = vec4(clip.x, -clip.y, 0.0, 1.0);
}
