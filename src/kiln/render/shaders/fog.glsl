// Fog that gets thinner with height. Include after light.glsl.

// Rgb is the light that the fog adds between the camera and a point, a is the share of the light
// from the point that still arrives.
vec4 fog_toward(vec3 position) {
    if (frame.fog_color_density.w <= 0.0) return vec4(0.0, 0.0, 0.0, 1.0);
    const vec3 offset = position - frame.camera_position.xyz;
    const float distance = length(offset);
    const vec3 direction = offset / max(distance, 1e-4);
    // The density changes exponentially along the way, which has an exact sum.
    const float thinner = frame.fog_shape.y;
    const float at_camera =
        frame.fog_color_density.w *
        exp(-clamp((frame.camera_position.y - frame.fog_shape.x) * thinner, -20.0, 50.0));
    const float change = offset.y * thinner;
    const float average = abs(change) > 1e-3 ? (1.0 - exp(-change)) / change : 1.0;
    const float through = exp(-min(at_camera * average * distance, 50.0));

    // Far away, fog has the color of the sky at the horizon.
    const vec3 level = normalize(vec3(direction.x, max(direction.y, 0.0) + 0.02, direction.z));
    vec3 light = sky_light(sky_reflection, level, (frame.sky.z - 1.0) * 0.6);
    // Around the sun it glows (Henyey-Greenstein).
    for (uint i = 0; i < frame.light_count; ++i) {
        // Shafts of light already contain this.
        if (uint(lights[i].direction_type.w) != kDirectional || frame.fog_shape.w > 0.0) continue;
        const float cosine = -dot(direction, lights[i].direction_type.xyz);
        const float g = 0.75;
        const float phase =
            (1.0 - g * g) / (4.0 * kPi * pow(1.0 + g * g - 2.0 * g * cosine, 1.5));
        light += lights[i].color.rgb * phase;
    }
    return vec4(light * frame.fog_color_density.rgb * (1.0 - through), through);
}
