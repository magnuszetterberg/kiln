#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "directions.glsl"
#include "frame.glsl"

// Averages the directions that the pixels of each 4x4 block looked in, without crossing edges, and
// adds up frames. Antialiasing cannot do that for them: next to something close to the camera, all
// neighbors are wrong in the same way, and then it takes what it knew before for a mistake.

layout(set = 0, binding = 0) uniform texture2D surface_normals;
layout(set = 0, binding = 1) uniform texture2D depth_buffer;
layout(set = 0, binding = 2) uniform texture2D raw_visibility;
layout(set = 0, binding = 3) uniform texture2D velocity_buffer;
layout(set = 0, binding = 4) uniform texture2D history;  // out_history of the frame before
layout(location = 0) out vec4 out_visibility;
layout(location = 1) out vec4 out_history;  // visibility, how many frames are in it, and distance

const float kMostFrames = 16.0;

// Visibility and the number of frames from the frame before, or 0 if this place was not seen then.
vec2 seen_before(ivec2 pixel, vec3 position, float tolerance) {
    if (frame.jitter.w == 0.0) return vec2(0.0);
    const float expected = (frame.previous_view_projection * vec4(position, 1.0)).w;
    const vec2 place = vec2(pixel) - texelFetch(velocity_buffer, pixel, 0).rg * frame.target_size;
    const ivec2 corner = ivec2(floor(place));
    const vec2 share = place - vec2(corner);
    vec2 sum = vec2(0.0);
    float total = 0.0;
    for (int i = 0; i < 4; ++i) {
        const ivec2 step = ivec2(i & 1, i >> 1);
        const ivec2 near = corner + step;
        if (any(lessThan(near, ivec2(0))) ||
            any(greaterThanEqual(near, ivec2(frame.target_size)))) {
            continue;
        }
        const vec4 old = texelFetch(history, near, 0);
        if (old.g == 0.0 || abs(old.b - expected) > tolerance) continue;
        const vec2 weight = mix(1.0 - share, share, vec2(step));
        sum += old.rg * weight.x * weight.y;
        total += weight.x * weight.y;
    }
    return total > 0.01 ? sum / total : vec2(0.0);
}

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
    if (depth == 0.0) {
        out_visibility = vec4(1.0);
        out_history = vec4(0.0);
        return;
    }
    const vec3 position = world_position(gl_FragCoord.xy, depth);
    const vec3 normal = decode_direction(texelFetch(surface_normals, pixel, 0).rg);
    const float tolerance = 0.02 * distance(position, frame.camera_position.xyz);
    float sum = 0.0;
    float total = 0.0;
    float least = 1.0;
    float most = 0.0;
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
            const float seen = texelFetch(raw_visibility, place, 0).r;
            sum += weight * seen;
            total += weight;
            if (weight > 0.1) {
                least = min(least, seen);
                most = max(most, seen);
            }
        }
    }
    float visible = sum / total;
    // What no direction finds any more has moved away.
    const vec2 before = seen_before(pixel, position, tolerance);
    const float frames = min(before.g + 1.0, kMostFrames);
    if (before.g > 0.0) visible = mix(clamp(before.r, least, most), visible, 1.0 / frames);
    out_visibility = vec4(vec3(visible), 1.0);
    const float away = 1.0 / (depth * frame.depth_to_distance.x + frame.depth_to_distance.y);
    out_history = vec4(visible, frames, away, 1.0);
}
