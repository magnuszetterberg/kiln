#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "directions.glsl"
#include "frame.glsl"

// Averages the directions that the pixels of each 4x4 block looked in, without crossing edges.

layout(set = 0, binding = 0) uniform texture2D surface_normals;
layout(set = 0, binding = 1) uniform texture2D depth_buffer;
layout(set = 0, binding = 2) uniform texture2D raw_visibility;
layout(location = 0) out vec4 out_visibility;

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
    if (depth == 0.0) {
        out_visibility = vec4(1.0);
        return;
    }
    const vec3 position = world_position(gl_FragCoord.xy, depth);
    const vec3 normal = decode_direction(texelFetch(surface_normals, pixel, 0).rg);
    const float tolerance = 0.02 * distance(position, frame.camera_position.xyz);
    float sum = 0.0;
    float total = 0.0;
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            const ivec2 place = pixel + ivec2(x, y);
            if (any(lessThan(place, ivec2(0))) ||
                any(greaterThanEqual(place, ivec2(frame.target_size)))) {
                continue;
            }
            const float sample_depth = texelFetch(depth_buffer, place, 0).r;
            if (sample_depth == 0.0) continue;
            // Half weight at the border makes all 16 directions count equally.
            float weight = (abs(x) == 2 ? 0.5 : 1.0) * (abs(y) == 2 ? 0.5 : 1.0);
            const vec3 offset = world_position(vec2(place) + 0.5, sample_depth) - position;
            weight *= max(0.0, 1.0 - abs(dot(offset, normal)) / tolerance);
            const vec3 sample_normal = decode_direction(texelFetch(surface_normals, place, 0).rg);
            weight *= pow(clamp(dot(normal, sample_normal), 0.0, 1.0), 8.0);
            sum += weight * texelFetch(raw_visibility, place, 0).r;
            total += weight;
        }
    }
    out_visibility = vec4(vec3(sum / total), 1.0);
}
