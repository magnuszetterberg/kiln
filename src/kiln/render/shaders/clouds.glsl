// Clouds with volume. Include after air_view.glsl. Distances are in meters.
layout(set = 0, binding = 28) uniform texture3D cloud_lumps;
layout(set = 0, binding = 129) uniform sampler lumps_sampler;

vec4 lumps_at(vec3 place, float level) {
    return textureLod(sampler3D(cloud_lumps, lumps_sampler), place, level);
}

// What only shows from high above: some countries have more clouds than others. Also how far the
// smaller pattern is moved there, so that nobody sees it repeat.
struct Region {
    float weather;
    vec2 moved;
};
Region region_at(vec2 moved, float wide) {
    // Each pattern is turned by another angle and bent by the next one, or their squares would show.
    const vec4 near = mix(lumps_at(vec3(mat2(0.36, 0.93, -0.93, 0.36) * moved / 127000.0, 0.27), 0.0),
                          vec4(0.5), smoothstep(6000.0, 25000.0, wide));
    const vec4 middle =
        mix(lumps_at(vec3(mat2(0.83, 0.56, -0.56, 0.83) * moved / 910000.0 + 0.1 * near.rb, 0.59), 0.0),
            vec4(0.5), smoothstep(40000.0, 160000.0, wide));
    const vec4 far =
        lumps_at(vec3(mat2(0.62, -0.78, 0.78, 0.62) * moved / 5300000.0 + 0.25 * middle.rb, 0.13), 0.0);
    return Region(0.5 * far.b + 0.35 * middle.b + 0.3 * near.b - 0.575,
                  60000.0 * (vec2(near.b, middle.b) - 0.5) + 25000.0 * (vec2(middle.r, near.r) - 0.5));
}

// How much light a meter of cloud takes away. Height goes from 0 at the bottom to 1 at the top.
// Wide is how many meters a pixel covers there, because what is smaller would flicker.
float cloud_at(vec3 position, float height, bool detailed, float wide) {
    if (height <= 0.0 || height >= 1.0) return 0.0;
    const vec2 moved = position.xz + frame.cloud_move.xy;
    // The sky around the camera does not depend on the region it is in.
    const Region here = region_at(moved, wide);
    const Region home = region_at(frame.camera_position.xz + frame.cloud_move.xy, wide);
    const vec2 away = (position.xz - frame.camera_position.xz) / 150000.0;
    const float close = exp(-dot(away, away));
    const vec2 place_of_weather = moved + here.moved - home.moved * close;
    // Where clouds are at all.
    const float weather =
        0.65 * mix(lumps_at(vec3(place_of_weather / 26000.0, 0.37), 0.0).b, 0.5,
                   smoothstep(1500.0, 6000.0, wide)) +
        0.35 * mix(lumps_at(vec3(place_of_weather / 9000.0, 0.81), 0.0).b, 0.5,
                   smoothstep(500.0, 2000.0, wide)) +
        1.3 * (here.weather - home.weather * close);
    const float amount =
        smoothstep(-0.12, 0.3, frame.clouds.x * 1.1 - 0.55 - (weather - 0.5) * 2.2 + 0.05);
    if (amount <= 0.0) return 0.0;
    // Flat at the bottom, and round at the top. Small clouds are not as high.
    const float profile = smoothstep(0.0, 0.1, height) *
                          (1.0 - smoothstep(0.25 + 0.45 * amount, 0.45 + 0.55 * amount, height));
    const vec3 place = vec3(moved.x, position.y - frame.cloud_step.z, moved.y);
    const float average = amount * profile * 0.3;
    const float blurred = smoothstep(150.0, 600.0, wide);
    if (blurred >= 1.0) return average * frame.clouds.w;
    const float shape = lumps_at(place / 4300.0, 0.0).r;
    const float edge = 1.0 - amount * profile * 0.72;
    float found = clamp((shape - edge) / (1.0 - edge + 1e-3), 0.0, 1.0);
    if (found > 0.0 && detailed) {
        const float small = lumps_at(place / 740.0, 0.0).g;
        // Wisps below, billows above.
        const float eaten = 0.42 * mix(1.0 - small, small, clamp(1.0 - height * 4.0, 0.0, 1.0));
        found = clamp((found - eaten) / (1.0 - eaten), 0.0, 1.0);
    }
    return mix(found, average, blurred) * frame.clouds.w;
}

float cloud_height(vec3 position) {
    // The layer follows the Earth, so that it meets the horizon.
    const vec2 away = (position.xz - frame.camera_position.xz) * 0.001;
    const float middle = kGroundRadius + height_of(position.y);
    const float square = dot(away, away);
    const float sinks = square / (sqrt(middle * middle + square) + middle) * 1000.0;
    return (position.y + sinks - frame.clouds.y) / frame.clouds.z;
}

float sharp_phase(float cosine, float g) {
    return (1.0 - g * g) / (4.0 * kPi * pow(1.0 + g * g - 2.0 * g * cosine, 1.5));
}

// What is left of sunlight where clouds are. The image of the air has none at all below the horizon and
// a good part of it just above, which would light all clouds from one moment to the next. In the
// real sky, clouds farther away get it later, and hills and other clouds are in the way.
vec3 light_at_rise(float radius, float up) {
    const float horizon = -sqrt(max(1.0 - pow(kGroundRadius / radius, 2.0), 0.0));
    return light_through_air(radius, max(up, horizon + 0.002)) * smoothstep(horizon, horizon + 0.08, up);
}

// The share of the light of the sun or the moon that a place in a cloud sends to the camera.
float light_in_cloud(vec3 position, vec3 to_light, float cosine, float pixel, bool detailed) {
    // What is between here and the light.
    float shade = 0.0;
    float way = 0.0;
    float next = 0.035 * frame.clouds.z;
    for (int step = 0; step < 5; ++step) {
        const vec3 other = position + to_light * (way + 0.5 * next);
        shade += cloud_at(other, cloud_height(other), step < 2 && detailed, pixel) * next;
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
    return arrives;
}

// Rgb is light from the clouds, and a is how much of what is behind them is visible. Away is how far
// they are. Nothing beyond the farthest place counts, which is in kilometers, as is wide: how much a
// pixel covers per kilometer of distance.
vec4 clouds_toward(vec3 direction, float farthest, float wide, int steps, float noise,
                   out float away) {
    away = 0.0;
    if (frame.clouds.x <= 0.0) return vec4(0.0, 0.0, 0.0, 1.0);
    const float eye = kGroundRadius + height_of(frame.camera_position.y);
    const float bottom = kGroundRadius + height_of(frame.clouds.y);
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
    // From above, they end where the Earth does.
    const bool above = eye > top;
    const float kFarthest = 140.0;
    if (from >= (above ? farthest : min(kFarthest, farthest))) return vec4(0.0, 0.0, 0.0, 1.0);
    to = min(to, min(above ? farthest : min(kFarthest, farthest), from + 14.0));
    // Inside of a cloud, one can only see a few steps far. So they are short near the camera, and get
    // longer farther away.
    const float way = (to - from) * 1000.0;
    const float growth = mix(2.4, 1.0, smoothstep(0.0, 3.0, from));

    // The sun, or at night the moon.
    const float middle = bottom + 0.6 * frame.clouds.z * 0.001;
    // Far below, it can be another time of the day.
    const vec3 up = above ? normalize(vec3(0.0, eye, 0.0) + direction * from) : vec3(0.0, 1.0, 0.0);
    const vec3 sun = frame.air_sunlight.rgb * light_at_rise(middle, dot(up, frame.air_sun.xyz));
    const vec3 moon = frame.air_moonlight.rgb * light_at_rise(middle, dot(up, frame.air_moon.xyz));
    // Around sunrise, both matter. Each has its own way through the clouds, so that one comes and the
    // other goes without a jump. Most of the time, one is so weak that it is left out.
    const float both = dot(sun + moon, vec3(1.0));
    const vec3 lights[2] = {sun, moon};
    const vec3 ways[2] = {frame.air_sun.xyz, frame.air_moon.xyz};
    const bool matters[2] = {dot(sun, vec3(1.0)) > 0.004 * both, dot(moon, vec3(1.0)) > 0.004 * both};
    const vec3 zenith = clear_sky(vec3(0.0, 1.0, 0.0));
    // The moon is opposite to the sun, so this is the same for both.
    const vec3 to_sun = frame.air_sun.xyz;
    const vec3 beside = 0.5 * (clear_sky(normalize(vec3(to_sun.x, 0.15, to_sun.z))) +
                               clear_sky(normalize(vec3(-to_sun.x, 0.15, -to_sun.z))));

    vec3 sum = vec3(0.0);
    float through = 1.0;
    float distance_sum = 0.0;
    float weights = 0.0;
    for (int i = 0; i < steps && through > 0.01; ++i) {
        const float between =
            way * (pow(float(i + 1) / float(steps), growth) - pow(float(i) / float(steps), growth));
        const float at = from * 1000.0 + way * pow((float(i) + noise) / float(steps), growth);
        const vec3 position = frame.camera_position.xyz + direction * at;
        const float height = cloud_height(position);
        const float pixel = at * wide;
        const float here = cloud_at(position, height, at < 30000.0, pixel);
        if (here <= 0.0) continue;
        vec3 lit = vec3(0.0);
        for (int k = 0; k < 2; ++k) {
            if (matters[k]) {
                lit += lights[k] * light_in_cloud(position, ways[k], dot(direction, ways[k]), pixel,
                                                  at < 30000.0);
            }
        }
        const vec3 color = lit * 1.9 +
                           mix(0.45 * beside, 0.35 * zenith + 0.35 * beside, clamp(height, 0.0, 1.0));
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
    float clear = exp(-away / 32000.0);
    if (above) {
        // Only the lower part of the way has much air.
        const float high = eye_height() - height_of(frame.clouds.y);
        clear = exp(-away / 32000.0 * 8.0 / high * (1.0 - exp(-high / 8.0)));
    }
    // The horizon is hazy, and the end of the clouds must not be seen.
    const float shown =
        max(smoothstep(kFarthest, 0.6 * kFarthest, from), smoothstep(0.0, 5.0, eye - top));
    const vec3 haze = clear_sky(direction) * (1.0 - 0.6 * smoothstep(0.7, 1.0, frame.clouds.x));
    sum = mix(haze * (1.0 - through), sum, clear);
    return vec4(sum * shown, mix(1.0, through, shown));
}
