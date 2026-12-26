// What is seen through glass that bends light. Include after light.glsl.
#include "glass_number.glsl"

layout(set = 0, binding = 20) uniform texture2D behind;  // every level is half the size
layout(set = 0, binding = 21) uniform texture2D depth_buffer;
// The nearest far side of glass that bends light: where it points to, and its glass_number.
layout(set = 0, binding = 30) uniform texture2D glass_back;
layout(set = 0, binding = 31) uniform texture2D glass_back_depth;

// The place on the screen, and the distance along the view direction.
vec3 on_screen(vec3 position) {
    const vec4 clip = frame.view_projection * vec4(position, 1.0);
    return vec3(clip.xy / clip.w * vec2(0.5, -0.5) + 0.5, clip.w);
}

ivec2 pixel_at(vec2 uv) {
    const ivec2 size = textureSize(depth_buffer, 0);
    return clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);
}

float depth_in_meters(float depth) {
    // The sky is far away, but not so far that numbers get inexact.
    return min(1.0 / max(depth * frame.depth_to_distance.x + frame.depth_to_distance.y, 1e-4), 1e4);
}

float distance_behind(vec2 uv) {
    return depth_in_meters(texelFetch(depth_buffer, pixel_at(uv), 0).r);
}

// Where light leaves glass.
struct Exit {
    vec3 position;
    vec3 normal;  // points into the glass
};

// Follows light inside of glass to its far side. Changes nothing if there is none, as in a mesh
// that is only a sheet.
void find_far_side(vec3 position, vec3 inside, vec3 forward, uint material, float thickness,
                   inout Exit exit) {
    const vec3 start = on_screen(position);
    const float forward_share = max(dot(inside, forward), 0.05);
    // The light is inside of the glass at the first distance, and outside at the second.
    float within = 0.0;
    float beyond = 0.0;
    float along = 0.0;
    float closest = 1e9;
    float reached = 0.0;
    vec3 normal = vec3(0.0);
    for (int i = 0; i < 8; ++i) {
        const vec2 uv = on_screen(position + inside * along).xy;
        const ivec2 pixel = pixel_at(uv);
        const float away = depth_in_meters(texelFetch(glass_back_depth, pixel, 0).r) - start.z;
        // Otherwise, it is past the outline of the glass.
        const bool found = texelFetch(glass_back, pixel, 0).w == glass_number(material) &&
                           away > start.z * 1e-4;
        if (i == 0) {
            if (!found) return;
            beyond = 4.0 * away / forward_share;
        }
        const float next = away / forward_share;
        const float error = abs(next - along);
        if (found && error < closest) {
            closest = error;
            reached = along;
            // Smoother than a single pixel.
            normal = textureLod(sampler2D(glass_back, sky_sampler), uv, 0.0).xyz;
        }
        if (found && error < 1e-4 * start.z) break;
        if (found && next > along) {
            within = along;
        } else {
            beyond = along;
        }
        along = found && next > within && next < beyond ? next : 0.5 * (within + beyond);
    }
    along = reached;
    if (dot(normal, normal) < 1e-4) return;
    normal = -normalize(normal);
    // A mesh that is much deeper than its glass is thick is hollow, such as a bulb. Its two sides
    // are far apart, and each is like a pane.
    const float solid = smoothstep(0.2, 0.4, thickness / max(along, 1e-4));
    exit.position = mix(exit.position, position + inside * along, solid);
    exit.normal = normalize(mix(exit.normal, normal, solid));
}

// Where light that comes from this direction is on the screen. Z is how far it went, or -1 if it
// comes from something that is not on the screen.
vec3 find_source(Exit exit, vec3 direction, vec3 forward, vec3 straight) {
    const float forward_share = dot(direction, forward);
    if (forward_share < 0.05) return vec3(straight.xy, -1.0);
    const float exit_distance = on_screen(exit.position).z;
    float along = max(distance_behind(straight.xy) - exit_distance, 0.0) / forward_share;
    vec3 place = straight;
    for (int i = 0; i < 4; ++i) {
        place = on_screen(exit.position + direction * along);
        const float found = distance_behind(clamp(place.xy, 0.0, 1.0));
        // Things in front of the glass are no part of what is behind it.
        if (found < straight.z) break;
        along = mix(along, max(found - exit_distance, 0.0) / forward_share, 0.8);
    }
    place = on_screen(exit.position + direction * along);
    if (place.z <= 0.0 || distance_behind(clamp(place.xy, 0.0, 1.0)) < straight.z) {
        return vec3(straight.xy, -1.0);
    }
    return vec3(place.xy, along);
}

// The light from a place that find_source found. Shrink is how many pixels there are in one here.
// Just beside the screen, things look much like those at its edge. What is farther away comes from
// light probes and the sky.
vec3 light_from(vec3 source, vec3 position, vec3 surface_normal, vec3 direction, vec3 view,
                float roughness, float slope, float shrink, float noise) {
    const vec3 forward = cross(frame.camera_up_pixel_scale.xyz,
                               frame.camera_right_occlusion_radius.xyz);
    const vec2 size = vec2(textureSize(behind, 0));
    // Rough surfaces send light in a cone.
    const float wide = slope * max(source.z, 0.0) * frame.camera_up_pixel_scale.w /
                       max(on_screen(position + direction * max(source.z, 0.0)).z, 0.01);
    const float turn = noise * 2.0 * kPi;
    const vec2 offset = vec2(cos(turn), sin(turn)) * wide * sqrt(fract(noise * 7.31)) * 0.7;
    const vec2 mirrored = 1.0 - abs(1.0 - abs(source.xy));
    const vec3 seen = textureLod(sampler2D(behind, sky_sampler), mirrored + offset / size,
                                 log2(max(max(wide, shrink), 1.0))).rgb;
    const vec2 beside = max(-source.xy, source.xy - 1.0);
    float on = (1.0 - smoothstep(0.2, 0.6, max(beside.x, beside.y))) *
               smoothstep(0.05, 0.2, dot(direction, forward));
    // Something in front of the glass is in the way. That does not matter to a pane, which hardly
    // changes what is behind it.
    if (source.z < 0.0) on *= smoothstep(0.95, 0.99, dot(direction, view));
    if (on >= 1.0) return seen;
    const ProbeLight nearby = probe_light(position, surface_normal, direction, -view, direction);
    const vec3 around = sky_light(sky_reflection, direction, roughness * (frame.sky.z - 1.0)) *
                            mix(1.0, nearby.sky, nearby.confidence) +
                        nearby.reflected * nearby.confidence;
    return mix(around, seen, on);
}

// How much light is thrown back where it leaves glass, beyond what a pane throws back that is seen
// straight. All of it if the angle is too flat.
float thrown_back(float cosine, float index) {
    const float sine = index * index * (1.0 - cosine * cosine);
    if (sine >= 1.0) return 1.0;
    const float outside = sqrt(1.0 - sine);
    const vec2 parts = vec2((index * cosine - outside) / (index * cosine + outside),
                            (cosine - index * outside) / (cosine + index * outside));
    const float least = (index - 1.0) * (index - 1.0) / ((index + 1.0) * (index + 1.0));
    return clamp((0.5 * dot(parts, parts) - least) / (1.0 - least), 0.0, 1.0);
}

float pixels_per_pixel(vec2 uv) {
    const vec2 place = uv * vec2(textureSize(behind, 0));
    // Where the picture jumps, a wide blur would only make a smear.
    return min(0.7 * max(length(dFdx(place)), length(dFdy(place))), 12.0);
}

// Follows light from the eye through glass, and looks up where it comes from. Thickness is only
// needed for sheets and for what is hollow.
vec3 light_through(Surface surface, vec3 surface_normal, vec3 position, uint material, float index,
                   float thickness, float noise) {
    const vec3 view = normalize(position - frame.camera_position.xyz);
    const vec3 forward = cross(frame.camera_up_pixel_scale.xyz,
                               frame.camera_right_occlusion_radius.xyz);
    const vec3 straight = on_screen(position);
    const vec3 inside = refract(view, surface.normal, 1.0 / index);
    Exit exit;
    exit.normal = surface.normal;
    exit.position = position + inside * thickness / max(-dot(surface.normal, inside), 0.2);
    find_far_side(position, inside, forward, material, thickness, exit);

    const float back = thrown_back(clamp(-dot(inside, exit.normal), 0.0, 1.0), index);
    vec3 out_direction = refract(inside, exit.normal, index);
    const vec3 back_direction = reflect(inside, exit.normal);
    if (dot(out_direction, out_direction) < 0.5) out_direction = back_direction;
    const vec3 out_source = find_source(exit, out_direction, forward, straight);
    const vec3 back_source = find_source(exit, back_direction, forward, straight);
    const float out_shrink = pixels_per_pixel(out_source.xy);
    const float back_shrink = pixels_per_pixel(back_source.xy);
    // The two sides of the glass add up.
    const float slope = surface.roughness * surface.roughness * (index - 1.0) * 1.4;
    vec3 light = vec3(0.0);
    if (back < 1.0) {
        light += (1.0 - back) * light_from(out_source, exit.position, surface_normal, out_direction,
                                           view, surface.roughness, slope, out_shrink, noise);
    }
    if (back > 0.0) {
        light += back * light_from(back_source, exit.position, surface_normal, back_direction, view,
                                   surface.roughness, slope, back_shrink, noise);
    }
    return light;
}

// Whether other glass that bends light is in front, all of it. What is seen through both is only
// bent by the first one.
bool is_behind_glass(vec2 pixel, float depth) {
    return texelFetch(glass_back_depth, ivec2(pixel), 0).r > depth * 1.001;
}
