// Data shared by all passes. Must match the structs in renderer.cpp.
layout(set = 0, binding = 256, std140) uniform Frame {
    mat4 view_projection;
    mat4 inverse_view_projection;
    vec4 camera_position;
    vec4 environment;
    uint light_count;
    float exposure;
    vec2 target_size;
    vec4 camera_right_occlusion_radius;
    vec4 camera_up_pixel_scale;  // w: how many pixels a meter covers at a distance of 1 meter
    vec4 sky;  // cosine and sine of its rotation, and the number of versions for reflections
} frame;

// Where a pixel's surface is, given its position in pixels and its depth.
vec3 world_position(vec2 pixel, float depth) {
    const vec2 uv = pixel / frame.target_size;
    const vec4 world = frame.inverse_view_projection *
                       vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    return world.xyz / world.w;
}

const float kPi = 3.14159265359;

// Fine, even noise from 0 to 1 that does not visibly repeat (interleaved gradient noise, Jimenez 2014).
float gradient_noise(vec2 pixel) {
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}
