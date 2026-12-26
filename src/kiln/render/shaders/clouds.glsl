// Clouds with volume. Include after air_view.glsl. Distances are in meters.
layout(set = 0, binding = 28) uniform texture3D cloud_lumps;
layout(set = 0, binding = 129) uniform sampler lumps_sampler;

vec4 lumps_at(vec3 place, float level) {
    return textureLod(sampler3D(cloud_lumps, lumps_sampler), place, level);
}

// How much light a meter of cloud takes away. Height goes from 0 at the bottom to 1 at the top.
float cloud_at(vec3 position, float height, bool detailed) {
    if (height <= 0.0 || height >= 1.0) return 0.0;
    const vec2 moved = position.xz + frame.cloud_move.xy;
    // Where clouds are at all.
    const float weather = 0.65 * lumps_at(vec3(moved / 26000.0, 0.37), 0.0).b +
                          0.35 * lumps_at(vec3(moved / 9000.0, 0.81), 0.0).b;
    const float amount =
        smoothstep(-0.12, 0.3, frame.clouds.x * 1.1 - 0.55 - (weather - 0.5) * 2.2 + 0.05);
    if (amount <= 0.0) return 0.0;
    // Flat at the bottom, and round at the top. Small clouds are not as high.
    const float profile = smoothstep(0.0, 0.1, height) *
                          (1.0 - smoothstep(0.25 + 0.45 * amount, 0.45 + 0.55 * amount, height));
    const vec3 place = vec3(moved.x, position.y, moved.y);
    const float shape = lumps_at(place / 4300.0, 0.0).r;
    const float edge = 1.0 - amount * profile * 0.72;
    float found = clamp((shape - edge) / (1.0 - edge + 1e-3), 0.0, 1.0);
    if (found <= 0.0) return 0.0;
    if (detailed) {
        const float small = lumps_at(place / 740.0, 0.0).g;
        // Wisps below, billows above.
        const float eaten = 0.42 * mix(1.0 - small, small, clamp(1.0 - height * 4.0, 0.0, 1.0));
        found = clamp((found - eaten) / (1.0 - eaten), 0.0, 1.0);
    }
    return found * frame.clouds.w;
}

float cloud_height(vec3 position) {
    // The layer follows the Earth, so that it meets the horizon.
    const vec2 away = (position.xz - frame.camera_position.xz) * 0.001;
    const float sinks = dot(away, away) / (2.0 * kGroundRadius) * 1000.0;
    return (position.y + sinks - frame.clouds.y) / frame.clouds.z;
}

float sharp_phase(float cosine, float g) {
    return (1.0 - g * g) / (4.0 * kPi * pow(1.0 + g * g - 2.0 * g * cosine, 1.5));
}

// Rgb is light from the clouds, and a is how much of what is behind them is visible. Away is how far
// they are.
vec4 clouds_toward(vec3 direction, int steps, float noise, out float away) {
    away = 0.0;
    if (frame.clouds.x <= 0.0) return vec4(0.0, 0.0, 0.0, 1.0);
    const float eye = kGroundRadius + frame.camera_position.y * 0.001;
    const float bottom = kGroundRadius + frame.clouds.y * 0.001;
    const float top = bottom + frame.clouds.z * 0.001;
    const float ground = to_ball(eye, direction.y, kGroundRadius, true);
    float from = 0.0;
    float to = 0.0;
    if (eye < bottom) {
        if (ground > 0.0) return vec4(0.0, 0.0, 0.0, 1.0);
        from = to_ball(eye, direction.y, bottom, false);
        to = to_ball(eye, direction.y, top, false);
    } else {
        const float low = to_ball(eye, direction.y, bottom, true);
        from = eye > top ? to_ball(eye, direction.y, top, true) : 0.0;
        if (from < 0.0) return vec4(0.0, 0.0, 0.0, 1.0);
        to = low > 0.0 ? low : to_ball(eye, direction.y, top, false);
    }
    const float kFarthest = 140.0;
    if (from >= kFarthest) return vec4(0.0, 0.0, 0.0, 1.0);
    to = min(to, min(kFarthest, from + 14.0));
    const float between = (to - from) * 1000.0 / float(steps);

    // The sun, or at night the moon.
    const float middle = bottom + 0.6 * frame.clouds.z * 0.001;
    const vec3 sun = frame.air_sunlight.rgb * light_through_air(middle, frame.air_sun.y);
    const vec3 moon = frame.air_moonlight.rgb * light_through_air(middle, frame.air_moon.y);
    const bool day = dot(sun, vec3(1.0)) >= dot(moon, vec3(1.0));
    const vec3 to_light = day ? frame.air_sun.xyz : frame.air_moon.xyz;
    const vec3 light = day ? sun : moon;
    const vec3 above = clear_sky(vec3(0.0, 1.0, 0.0));
    const vec3 beside = 0.5 * (clear_sky(normalize(vec3(to_light.x, 0.15, to_light.z))) +
                               clear_sky(normalize(vec3(-to_light.x, 0.15, -to_light.z))));
    const float cosine = dot(direction, to_light);

    vec3 sum = vec3(0.0);
    float through = 1.0;
    float distance_sum = 0.0;
    float weights = 0.0;
    for (int i = 0; i < steps && through > 0.01; ++i) {
        const float at = from * 1000.0 + (float(i) + noise) * between;
        const vec3 position = frame.camera_position.xyz + direction * at;
        const float height = cloud_height(position);
        const float here = cloud_at(position, height, at < 30000.0);
        if (here <= 0.0) continue;
        // What is between here and the light.
        float shade = 0.0;
        float way = 0.0;
        float next = 0.035 * frame.clouds.z;
        for (int step = 0; step < 5; ++step) {
            const vec3 other = position + to_light * (way + 0.5 * next);
            shade += cloud_at(other, cloud_height(other), step < 2) * next;
            way += next;
            next *= 1.9;
        }
        // Light that is scattered many times gets deeper into a cloud, and loses its direction
        // (Wrenninge et al. 2013).
        float arrives = 0.0;
        float strength = 1.0;
        float reach = 1.0;
        float turned = 1.0;
        for (int bounce = 0; bounce < 4; ++bounce) {
            const float phase = mix(sharp_phase(cosine, 0.75 * turned),
                                    sharp_phase(cosine, -0.25 * turned), 0.4);
            arrives += strength * phase * exp(-shade * reach);
            strength *= 0.62;
            reach *= 0.3;
            turned *= 0.5;
        }
        const vec3 color = light * arrives * 1.9 +
                           mix(0.45 * beside, 0.35 * above + 0.35 * beside, clamp(height, 0.0, 1.0));
        const float left = exp(-here * between);
        const float added = through * (1.0 - left);
        sum += color * added;
        distance_sum += at * added;
        weights += added;
        through *= left;
    }
    if (weights <= 0.0) return vec4(0.0, 0.0, 0.0, 1.0);
    // The loop ends before nothing is left, and the sun would still shine through that.
    through = max(through - 0.01, 0.0) / 0.99;
    // Air between here and there.
    away = distance_sum / weights;
    const float clear = exp(-away / 32000.0);
    // The horizon is hazy, and the end of the clouds must not be seen.
    const float shown = smoothstep(kFarthest, 0.6 * kFarthest, from);
    const vec3 haze = clear_sky(direction) * (1.0 - 0.6 * smoothstep(0.7, 1.0, frame.clouds.x));
    sum = mix(haze * (1.0 - through), sum, clear);
    return vec4(sum * shown, mix(1.0, through, shown));
}
