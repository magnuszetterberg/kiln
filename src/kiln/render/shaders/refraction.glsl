// What is seen through glass that bends light. Include after light.glsl.
layout(set = 0, binding = 20) uniform texture2D behind;  // every level is half the size
layout(set = 0, binding = 21) uniform texture2D depth_buffer;

// The place on the screen, and the distance along the view direction.
vec3 on_screen(vec3 position) {
    const vec4 clip = frame.view_projection * vec4(position, 1.0);
    return vec3(clip.xy / clip.w * vec2(0.5, -0.5) + 0.5, clip.w);
}

float distance_behind(vec2 uv) {
    const ivec2 size = textureSize(depth_buffer, 0);
    const ivec2 pixel = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
    // The sky is far away, but not so far that numbers get inexact.
    return min(1.0 / max(depth * frame.depth_to_distance.x + frame.depth_to_distance.y, 1e-4), 1e4);
}

// Follows light from the eye through something round or flat, and looks up where it comes from.
// What is not on the screen comes from light probes and the sky.
vec3 light_through(Surface surface, vec3 surface_normal, vec3 position, float index,
                   float thickness, float noise) {
    const vec3 view = normalize(position - frame.camera_position.xyz);
    const vec3 inside = refract(view, surface.normal, 1.0 / index);
    // How much the surface curves tells if the far side is that of a ball or that of a pane.
    const vec3 dx = dFdx(position), dy = dFdy(position);
    const vec3 nx = dFdx(surface_normal), ny = dFdy(surface_normal);
    const float curve = sqrt((dot(nx, nx) + dot(ny, ny)) / max(dot(dx, dx) + dot(dy, dy), 1e-12));
    const float round_share = smoothstep(0.2, 0.9, curve * thickness * 0.5);
    const float through = -dot(surface.normal, inside);
    // In a pane, the way gets longer at an angle. In a ball, it gets shorter.
    const float path = thickness * mix(1.0 / max(through, 0.2), through, round_share);
    const vec3 exit = position + inside * path;
    // Points to the inside. That of a ball points to its middle.
    const vec3 far_normal = normalize(mix(
        surface.normal, -normalize(inside * path + surface.normal * thickness * 0.5), round_share));
    vec3 direction = refract(inside, far_normal, index);
    // Light that cannot leave is thrown back several times. Any direction is as good.
    if (dot(direction, direction) < 0.5) direction = inside;

    // Where the light meets something that is on the screen.
    const vec3 forward = cross(frame.camera_up_pixel_scale.xyz,
                               frame.camera_right_occlusion_radius.xyz);
    const vec3 straight = on_screen(position);
    const float forward_share = max(dot(direction, forward), 0.05);
    const float exit_distance = on_screen(exit).z;
    float along = max(distance_behind(straight.xy) - exit_distance, 0.0) / forward_share;
    vec3 place = straight;
    for (int i = 0; i < 4; ++i) {
        place = on_screen(exit + direction * along);
        const float found = distance_behind(clamp(place.xy, 0.0, 1.0));
        // Things in front of the glass are no part of what is behind it.
        if (found < straight.z) break;
        along = mix(along, max(found - exit_distance, 0.0) / forward_share, 0.8);
    }
    place = on_screen(exit + direction * along);
    const bool lost =
        place.z <= 0.0 || distance_behind(clamp(place.xy, 0.0, 1.0)) < straight.z;
    if (lost) {
        place = vec3(straight.xy, max(straight.z, 0.01));
    }

    // Rough surfaces send light in a cone. The two sides add up.
    const float slope = surface.roughness * surface.roughness * (index - 1.0) * 1.4;
    const float wide = slope * along * frame.camera_up_pixel_scale.w / place.z;
    const float turn = noise * 2.0 * kPi;
    const vec2 offset = vec2(cos(turn), sin(turn)) * wide * sqrt(fract(noise * 7.31)) * 0.7;
    const vec2 size = vec2(textureSize(behind, 0));
    const vec2 uv = place.xy + offset / size;
    const vec3 seen =
        textureLod(sampler2D(behind, sky_sampler), uv, log2(max(wide, 1.0))).rgb;

    const vec2 edge = min(place.xy, 1.0 - place.xy) * vec2(size.x / size.y, 1.0);
    float on = smoothstep(0.0, 0.04, min(edge.x, edge.y) + 0.02) *
               smoothstep(-0.1, 0.1, dot(direction, forward));
    if (lost) on *= 1.0 - round_share;  // a pane hardly changes what is behind it, a ball does
    if (on >= 1.0) return seen;
    const ProbeLight nearby =
        probe_light(position, surface_normal, direction, -view, direction);
    const vec3 around =
        sky_light(sky_reflection, direction, surface.roughness * (frame.sky.z - 1.0)) *
            mix(1.0, nearby.sky, nearby.confidence) +
        nearby.reflected * nearby.confidence;
    return mix(around, seen, on);
}
