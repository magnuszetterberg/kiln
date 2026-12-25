#version 460

// The top left corner of the screen is (0, 0).
layout(location = 0) out vec2 out_uv;

void main() {
    // One triangle that covers the screen.
    const vec2 corner = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    out_uv = vec2(corner.x, 1.0 - corner.y);
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
