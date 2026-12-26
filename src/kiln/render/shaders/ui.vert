#version 460
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"

struct Quad {
    vec4 rect;
    vec4 color;
    vec2 atlas;
    float radius;
    float kind;
    float turn;
    float image;
    vec2 unused;
    vec4 clip;
};
layout(set = 0, binding = 0, std430) readonly buffer Quads { Quad quads[]; };

layout(location = 0) out vec2 out_position;  // in pixels from the quad's top left corner
layout(location = 1) flat out uint out_quad;
layout(location = 2) out vec2 out_screen;  // in pixels from the corner of the picture

void main() {
    const vec2 corners[6] = vec2[](vec2(0, 0), vec2(0, 1), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(1, 0));
    const Quad quad = quads[gl_InstanceIndex];
    out_position = corners[gl_VertexIndex] * quad.rect.zw;
    out_quad = gl_InstanceIndex;
    const vec2 middle = 0.5 * quad.rect.zw;
    const vec2 arm = out_position - middle;
    const vec2 turned = vec2(cos(quad.turn) * arm.x - sin(quad.turn) * arm.y,
                             sin(quad.turn) * arm.x + cos(quad.turn) * arm.y);
    out_screen = quad.rect.xy + middle + turned;
    const vec2 screen = out_screen / frame.output_size_bloom.xy;
    gl_Position = vec4(screen.x * 2.0 - 1.0, 1.0 - screen.y * 2.0, 0.0, 1.0);
}
