#version 460
#extension GL_GOOGLE_include_directive : require
#include "frame.glsl"

struct Quad {
    vec4 rect;
    vec4 color;
    vec2 atlas;
    float radius;
    float is_glyph;
};
layout(set = 0, binding = 0, std430) readonly buffer Quads { Quad quads[]; };

layout(location = 0) out vec2 out_position;  // in pixels from the quad's top left corner
layout(location = 1) flat out uint out_quad;

void main() {
    const vec2 corners[6] = vec2[](vec2(0, 0), vec2(0, 1), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(1, 0));
    const Quad quad = quads[gl_InstanceIndex];
    out_position = corners[gl_VertexIndex] * quad.rect.zw;
    out_quad = gl_InstanceIndex;
    const vec2 screen = (quad.rect.xy + out_position) / frame.output_size_bloom.xy;
    gl_Position = vec4(screen.x * 2.0 - 1.0, 1.0 - screen.y * 2.0, 0.0, 1.0);
}
