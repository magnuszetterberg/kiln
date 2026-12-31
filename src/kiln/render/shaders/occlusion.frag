#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "directions.glsl"
#include "frame.glsl"
#include "small_depth.glsl"

// How much of the surroundings each point sees, found by searching the depth buffer (visibility
// bitmask, Therrien et al. 2023). The space above a point is cut into slices that contain the view
// direction. Each slice is an arc of 32 sectors, and nearby surfaces cover some of them.

layout(set = 0, binding = 0) uniform texture2D surface_normals;
layout(set = 0, binding = 1) uniform texture2D depth_buffer;
layout(set = 0, binding = 2) uniform texture2D small_depth;
layout(location = 0) out vec4 out_visibility;

const int kSteps = 16;  // to each side
const float kSectors = 32.0;
const float kFar = 4.0 * float(kDepthTile);  // in pixels

// asin(c) + c * sqrt(1 - c * c), at most 0.004 off.
float bent(float c) {
    return c * (1.9782875 + c * c * (-0.2133894 - 0.1941017 * c * c));
}

vec2 bent(vec2 c) {
    return c * (1.9782875 + c * c * (-0.2133894 - 0.1941017 * c * c));
}

// From the camera to what a pixel shows, along its right, its up, and its view. Those need fewer
// steps than places in the world. Pixel is where it is from the middle of the picture, in meters at
// a distance of 1 meter.
vec3 seen_at(vec2 pixel, float depth) {
    return vec3(pixel, 1.0) /
           (depth * frame.depth_to_distance.x + frame.depth_to_distance.y);
}

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
    const float radius = frame.camera_right_occlusion_radius.w;
    if (depth == 0.0 || radius <= 0.0) {
        out_visibility = vec4(1.0);
        return;
    }
    const vec3 right = frame.camera_right_occlusion_radius.xyz;
    const vec3 up = frame.camera_up_pixel_scale.xyz;
    // Screen rows count downward.
    const vec2 pixel_size = vec2(1.0, -1.0) / frame.camera_up_pixel_scale.w;
    const vec2 middle = frame.jitter.xy + 0.5 * frame.target_size;
    const vec3 position = seen_at((gl_FragCoord.xy - middle) * pixel_size, depth);
    const vec3 view = -normalize(position);
    const vec3 normal = decode_direction(texelFetch(surface_normals, pixel, 0).rg) *
                        mat3(right, up, cross(up, right));
    const float radius_pixels =
        min(radius * frame.camera_up_pixel_scale.w / position.z, 0.3 * frame.target_size.y);
    // Surfaces are assumed to be this thick, so light can pass behind thin objects.
    const float thickness = 0.25 * radius;

    // Every pixel in a 4x4 block looks in different directions, and at different distances. The blur
    // pass combines them. Noise that does not follow the blocks would be left over as stripes.
    const int order[16] = int[](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    const float turn = (float(order[(pixel.y & 3) * 4 + (pixel.x & 3)]) + 0.5) / 16.0 +
                       0.618034 * mod(frame.jitter.z, 64.0);
    const float noise = (float(order[(pixel.x & 3) * 4 + (pixel.y & 3)]) + 0.5) / 16.0 +
                        0.754878 * mod(frame.jitter.z, 64.0);

    const float turned = fract(turn) * kPi;
    const vec2 direction = vec2(cos(turned), sin(turned));
    const vec3 side = vec3(direction, 0.0);
    const vec3 tangent = normalize(side - view * dot(side, view));
    // The normal inside of the slice, seen from the view direction.
    vec2 flat_normal = vec2(max(dot(normal, view), 0.0), dot(normal, tangent));
    flat_normal /= max(length(flat_normal), 1e-4);
    // Light from an angle matters to a diffuse surface by the cosine to its normal (integral from
    // Jimenez 2016). Sectors are spaced so that each one matters equally. Written with the cosine c
    // of the angle to the view direction, a place in the slice is at
    // 0.5 + (1 - c * c) * shares.x - bent(c) * shares.y, from 0 to 1.
    const float all = flat_normal.x * flat_normal.x * flat_normal.x +
                      flat_normal.y * bent(flat_normal.y);
    // At least 1, unless the normal is exactly across the slice.
    const vec2 shares = 0.5 * flat_normal / max(all, 1e-4);
    // A different start on each side, so that the steps do not show as rings.
    const vec2 starts = fract(vec2(noise, noise + 0.618034));

    uint covered = 0;
    for (int i = 0; i < 2 * kSteps; ++i) {
        const float sign_of_side = (i & 1) == 0 ? 1.0 : -1.0;
        const float jitter = starts[i & 1];
        const float t = (float(i / 2) + jitter) / float(kSteps);
        const float offset = 1.0 + t * t * radius_pixels;
        const vec2 aim =
            gl_FragCoord.xy + sign_of_side * offset * vec2(direction.x, -direction.y);
        if (any(lessThan(aim, vec2(0.0))) || any(greaterThanEqual(aim, frame.target_size))) {
            continue;
        }
        // Far away, it does not matter which pixel of a tile this finds, as long as the place is
        // that of the same pixel.
        const bool is_far = offset > kFar;
        const ivec2 tile = ivec2(aim) / kDepthTile;
        const ivec2 place = is_far ? pixel_of_tile(tile) : ivec2(aim);
        if (place == pixel) continue;
        const float sample_depth = is_far ? texelFetch(small_depth, tile, 0).r
                                          : texelFetch(depth_buffer, place, 0).r;
        if (sample_depth == 0.0) continue;
        const vec3 front =
            seen_at((vec2(place) + 0.5 - middle) * pixel_size, sample_depth) - position;
        const float per_length = inversesqrt(dot(front, front));
        const float reach = 1.0 / (per_length * radius);
        // Skip what is level with the surface. Seen at a flat angle, rounding to whole pixels
        // would otherwise make a floor cover itself.
        if (reach >= 1.0 || dot(front, normal) * per_length < 0.03) continue;
        const vec3 back = front - view * thickness;
        // Not below the surface.
        const vec2 cosines = max(vec2(dot(front, view) * per_length,
                                      dot(back, view) * inversesqrt(dot(back, back))),
                                 -sign_of_side * flat_normal.y);
        const vec2 ends = 0.5 + (1.0 - cosines * cosines) * sign_of_side * shares.x -
                          bent(cosines) * shares.y;
        const float low = clamp(min(ends.x, ends.y), 0.0, 1.0);
        float high = clamp(max(ends.x, ends.y), 0.0, 1.0);
        // Fade out toward the radius, so that there is no visible edge.
        high = mix(low, high, clamp((1.0 - reach) * 4.0, 0.0, 1.0));
        const uint from = uint(low * kSectors + jitter);
        const uint to = uint(high * kSectors + jitter);
        if (to > from) {
            covered |= bitfieldInsert(0u, 0xFFFFFFFFu, int(from), int(min(to, 32u) - from));
        }
    }
    out_visibility = vec4(vec3(1.0 - float(bitCount(covered)) / kSectors), 1.0);
}
