#version 460

layout(location = 0) in vec2 in_corner;
layout(location = 1) flat in vec3 in_color;
layout(location = 0) out vec4 out_color;  // added to the picture

void main() {
    const float edge = 1.0 - dot(in_corner, in_corner);
    if (edge <= 0.0) discard;
    out_color = vec4(in_color * edge * edge, 0.0);
}
