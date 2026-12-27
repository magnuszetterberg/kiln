// Fog that gets thinner with height. Include after light.glsl.
#include "fog_share.glsl"
#include "air.glsl"
#include "air_before.glsl"

// Rgb is the light that fog and air add between the camera and a point, a is the share of the light
// from the point that still arrives.
vec4 fog_toward(vec3 position) {
    const vec4 air = air_before(position);
    if (frame.fog_color_density.w <= 0.0) return air;
    const vec3 offset = position - frame.camera_position.xyz;
    const float distance = length(offset);
    const vec3 direction = offset / max(distance, 1e-4);
    const float through = fog_share(position);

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
    const vec3 fog = light * frame.fog_color_density.rgb * (1.0 - through);
    return vec4(air.rgb * through + fog, air.a * through);
}
