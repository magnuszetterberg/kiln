// Data shared by all passes. Must match the structs in renderer.cpp.
layout(set = 0, binding = 256, std140) uniform Frame {
    mat4 view_projection;
    mat4 inverse_view_projection;
    vec4 camera_position;
    vec4 environment;
    uint light_count;
    float exposure;
    vec2 target_size;
} frame;

const float kPi = 3.14159265359;
