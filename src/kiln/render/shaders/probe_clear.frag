#version 460

layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_normal;
layout(location = 2) out vec4 out_emissive;
layout(location = 3) out float out_distance;  // 0 where there is only sky

void main() {
    out_color = vec4(0.0);
    out_normal = vec2(0.0);
    out_emissive = vec4(0.0);
    out_distance = 0.0;
}
