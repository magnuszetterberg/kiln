#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "directions.glsl"
#include "frame.glsl"

// How much of the surroundings each point sees, found by searching the depth buffer (visibility
// bitmask, Therrien et al. 2023). The space above a point is cut into slices that contain the view
// direction. Each slice is an arc of 32 sectors, and nearby surfaces cover some of them.

layout(set = 0, binding = 0) uniform texture2D surface_normals;
layout(set = 0, binding = 1) uniform texture2D depth_buffer;
layout(location = 0) out vec4 out_visibility;

const int kSlices = 1;
const int kSteps = 16;
const float kSectors = 32.0;

// Unlit light arriving between the view direction and an angle in the slice, weighted by how much
// it matters to a diffuse surface whose normal is at the angle gamma (integral from Jimenez 2016).
float arc_weight(float angle, float gamma) {
    return sign(angle) * 0.25 * (cos(gamma) - cos(2.0 * angle - gamma) + 2.0 * angle * sin(gamma));
}

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
    const float radius = frame.camera_right_occlusion_radius.w;
    if (depth == 0.0 || radius <= 0.0) {
        out_visibility = vec4(1.0);
        return;
    }
    const vec3 position = world_position(gl_FragCoord.xy, depth);
    const vec3 normal = decode_direction(texelFetch(surface_normals, pixel, 0).rg);
    const vec3 view = normalize(frame.camera_position.xyz - position);
    const vec3 right = frame.camera_right_occlusion_radius.xyz;
    const vec3 up = frame.camera_up_pixel_scale.xyz;
    const float view_depth =
        max(dot(frame.camera_position.xyz - position, cross(right, up)), 1e-4);
    const float radius_pixels =
        min(radius * frame.camera_up_pixel_scale.w / view_depth, 0.3 * frame.target_size.y);
    // Surfaces are assumed to be this thick, so light can pass behind thin objects.
    const float thickness = 0.25 * radius;

    // Every pixel in a 4x4 block looks in different directions, and at different distances. The blur
    // pass combines them. Noise that does not follow the blocks would be left over as stripes.
    const int order[16] = int[](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    const float turn = (float(order[(pixel.y & 3) * 4 + (pixel.x & 3)]) + 0.5) / 16.0 +
                       0.618034 * mod(frame.jitter.z, 64.0);
    const float noise = (float(order[(pixel.x & 3) * 4 + (pixel.y & 3)]) + 0.5) / 16.0 +
                        0.754878 * mod(frame.jitter.z, 64.0);

    float visible = 0.0;
    float total = 0.0;
    for (int slice = 0; slice < kSlices; ++slice) {
        const float turned = (float(slice) + fract(turn)) / float(kSlices) * kPi;
        const vec2 direction = vec2(cos(turned), sin(turned));
        const vec3 side = right * direction.x + up * direction.y;
        const vec3 tangent = normalize(side - view * dot(side, view));
        const vec3 axis = cross(tangent, view);
        const vec3 flat_normal = normal - axis * dot(normal, axis);
        const float flat_length = max(length(flat_normal), 1e-4);
        const float gamma = sign(dot(tangent, flat_normal)) *
                            acos(clamp(dot(flat_normal, view) / flat_length, -1.0, 1.0));
        const float first = arc_weight(gamma - 0.5 * kPi, gamma);
        const float arc = max(arc_weight(gamma + 0.5 * kPi, gamma) - first, 1e-4);

        uint covered = 0;
        for (int i = 0; i < 2 * kSteps; ++i) {
            const float sign_of_side = (i & 1) == 0 ? 1.0 : -1.0;
            // A different start in every direction, so that the steps do not show as rings.
            const float jitter = fract(noise + 0.618034 * float(2 * slice + (i & 1)));
            const float t = (float(i / 2) + jitter) / float(kSteps);
            const float offset = sign_of_side * (1.0 + t * t * radius_pixels);
            // Screen rows count downward.
            const vec2 place = floor(gl_FragCoord.xy + offset * vec2(direction.x, -direction.y));
            if (any(lessThan(place, vec2(0.0))) ||
                any(greaterThanEqual(place, frame.target_size)) || ivec2(place) == pixel) {
                continue;
            }
            const float sample_depth = texelFetch(depth_buffer, ivec2(place), 0).r;
            if (sample_depth == 0.0) continue;
            const vec3 front = world_position(place + 0.5, sample_depth) - position;
            const float reach = length(front) / radius;
            // Skip what is level with the surface. Seen at a flat angle, rounding to whole pixels
            // would otherwise make a floor cover itself.
            if (reach >= 1.0 || dot(front, normal) < 0.03 * length(front)) continue;
            const vec3 back = front - view * thickness;
            const vec2 cosines = vec2(dot(normalize(front), view), dot(normalize(back), view));
            const vec2 angles = clamp(sign_of_side * acos(clamp(cosines, -1.0, 1.0)),
                                      gamma - 0.5 * kPi, gamma + 0.5 * kPi);
            // Sectors are spaced so that each one matters equally to the surface.
            const vec2 ends = (vec2(arc_weight(angles.x, gamma), arc_weight(angles.y, gamma)) -
                               first) / arc;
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
        const float weight = flat_length * arc;
        visible += weight * (1.0 - float(bitCount(covered)) / kSectors);
        total += weight;
    }
    out_visibility = vec4(vec3(visible / total), 1.0);
}
