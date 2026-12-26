#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
// Light enters skin and wax at one place, and leaves it at another. This looks at the light around
// each pixel, and adds up what arrives here (Golubev 2018).
#include "frame.glsl"
#include "noise.glsl"

layout(set = 0, binding = 0) uniform texture2D skin_light;  // alpha is how far it spreads
layout(set = 0, binding = 1) uniform texture2D depth_buffer;
layout(set = 0, binding = 2) uniform texture2D albedo;
layout(location = 0) out vec4 out_light;

float distance_of(ivec2 pixel) {
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
    return 1.0 / (depth * frame.depth_to_distance.x + frame.depth_to_distance.y);
}

// How much light arrives at this distance, for each color (Christensen and Burley 2015).
vec3 profile(float away, vec3 shape) {
    const vec3 a = exp(-away / (3.0 * shape));
    return (a * a * a + a) / (8.0 * kPi * shape * max(away, 1e-5));
}

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const vec4 center = texelFetch(skin_light, pixel, 0);
    if (center.a <= 0.0) discard;
    // Red light gets the farthest.
    const vec3 shape = center.a / 3.0 * vec3(1.0, 0.45, 0.25);
    const float away = distance_of(pixel);
    const float pixels = frame.camera_up_pixel_scale.w / away;  // for one meter
    vec3 light = center.rgb;
    if (shape.r * pixels > 0.4) {
        const int kSamples = 28;
        const float turn = gradient_noise(gl_FragCoord.xy) * 2.0 * kPi;
        const float offset = fract(gradient_noise(gl_FragCoord.yx + 17.0));
        const ivec2 last = textureSize(skin_light, 0) - 1;
        vec3 sum = vec3(0.0);
        vec3 weights = vec3(0.0);
        for (int i = 0; i < kSamples; ++i) {
            // Distances are spread like the light, so every sample counts the same for red.
            const float u = 1.0 - (float(i) + offset) / float(kSamples) * 0.995;
            const float g = 1.0 + 4.0 * u * (2.0 * u + sqrt(1.0 + 4.0 * u * u));
            const float n = pow(g, -1.0 / 3.0);
            const float radius = 3.0 * shape.r * log((1.0 + g * n * n + n) / (4.0 * u));
            const float angle = turn + float(i) * 2.39996323;
            const ivec2 place = clamp(
                pixel + ivec2(round(vec2(cos(angle), sin(angle)) * radius * pixels)), ivec2(0), last);
            const vec4 there = texelFetch(skin_light, place, 0);
            if (there.a <= 0.0) continue;
            const float deeper = distance_of(place) - away;
            const vec3 weight = profile(sqrt(radius * radius + deeper * deeper), shape) /
                                profile(radius, shape).r;
            sum += there.rgb * weight;
            weights += weight;
        }
        light = (sum + center.rgb * 0.05) / (weights + 0.05);
    }
    out_light = vec4(light * texelFetch(albedo, pixel, 0).rgb, 0.0);
}
