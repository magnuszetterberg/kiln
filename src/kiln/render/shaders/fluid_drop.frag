#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
// The front of a ball, of which the nearest one stays, and sums over all of them. Everything is
// half
// as large as the picture.
#include "frame.glsl"

layout(set = 0, binding = 21) uniform texture2D depth_buffer;
layout(location = 0) in vec2 in_corner;
layout(location = 1) flat in vec2 in_ball;
layout(location = 2) flat in vec4 in_about;
layout(location = 0) out float out_near;  // 1 / the distance along the view
layout(location = 1) out vec4 out_sums;   // meters of water, meters of it that are foam, and motion by meters

void main() {
    const float beside = dot(in_corner, in_corner);
    if (beside > 1.0) discard;
    const float away = in_ball.x - in_ball.y * sqrt(1.0 - beside);
    if (away <= 0.0) discard;
    const vec2 to_distance = frame.depth_to_distance.xy;
    const float solid = texelFetch(depth_buffer, ivec2(gl_FragCoord.xy), 0).r;
    if (away * (solid * to_distance.x + to_distance.y) > 1.0) discard;
    out_near = 1.0 / away;
    // Softer than a ball, with the volume that a drop really has.
    const float share = (1.0 - beside) * (1.0 - beside) * in_about.x;
    out_sums = share * vec4(1.0, in_about.yzw);
}
