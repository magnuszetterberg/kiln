// The air between the camera and a place, for what is far away. Include after air.glsl. It is
// calculated for each pixel, because the images of the sky only know what is behind everything.

// How much sunlight gets down to a height. The way through the air is longer for a low sun (Kasten
// and Young 1989).
vec3 sunlight_at(float height, float up) {
    const float degrees_up = max(degrees(asin(clamp(up, -1.0, 1.0))), -2.0);
    const float way = 1.0 / (max(up, 0.0) + 0.50572 * pow(degrees_up + 6.07995, -1.6364));
    const vec3 lost = exp(-height / 8.0) * 8.0 * vec3(0.005802, 0.013558, 0.0331) +
                      frame.air_sunlight.w * exp(-height / 1.2) * 1.2 * vec3(0.00444) +
                      clamp((40.0 - height) / 30.0, 0.0, 1.0) * 15.0 *
                          vec3(0.00065, 0.001881, 0.000085);
    // Behind the Earth, it is night.
    const float dip = -sqrt(max(height, 0.0) * 2.0 / kGroundRadius);
    return exp(-lost * way) * smoothstep(dip - 0.03, dip + 0.02, up);
}

// Rgb is the light that the air adds, a is the share of the light from there that still arrives.
vec4 air_before(vec3 position) {
    const float amount = frame.cloud_move.w;
    if (frame.air_sun.w <= 0.0 || amount <= 0.0) return vec4(0.0, 0.0, 0.0, 1.0);
    const vec3 offset = (position - frame.camera_position.xyz) * 0.001;
    const float away = max(length(offset), 1e-6);
    const vec3 direction = offset / away;
    const float radius = eye_radius();
    // Higher up, there is too little to see.
    const float kHighest = kGroundRadius + 60.0;
    float from = 0.0;
    if (radius > kHighest) {
        from = to_ball(radius, direction.y, kHighest, true);
        if (from < 0.0 || from >= away) return vec4(0.0, 0.0, 0.0, 1.0);
    }
    const float way = away - from;
    const bool from_above = offset.y < 0.0;
    const bool day = frame.air_sun.y > -0.1 || radius > kHighest;
    const vec3 to_light = day ? frame.air_sun.xyz : frame.air_moon.xyz;
    const vec3 light = day ? frame.air_sunlight.rgb : frame.air_moonlight.rgb;
    const float cosine = dot(direction, to_light);
    const float air_phase = 3.0 / (16.0 * kPi) * (1.0 + cosine * cosine);
    const float g = 0.8;
    const float dust_phase = 3.0 / (8.0 * kPi) * (1.0 - g * g) * (1.0 + cosine * cosine) /
                             ((2.0 + g * g) * pow(1.0 + g * g - 2.0 * g * cosine, 1.5));
    // As much as light that is scattered more than once adds, on average.
    const float kBounced = 0.08;
    const int kSteps = 12;
    vec3 sum = vec3(0.0);
    vec3 through = vec3(1.0);
    float before = 0.0;
    for (int i = 0; i < kSteps; ++i) {
        // Closer together at the lower end, where most of the air is.
        const float share = float(i + 1) / float(kSteps);
        const float next = way * (from_above ? 1.0 - (1.0 - share) * (1.0 - share) : share * share);
        const float between = next - before;
        const vec3 place =
            vec3(0.0, radius, 0.0) + direction * (from + before + 0.5 * between);
        before = next;
        const float here = length(place);
        const Air air = air_at(max(here - kGroundRadius, 0.0));
        const vec3 arrives =
            sunlight_at(max(here - kGroundRadius, 0.0), dot(place, to_light) / here);
        const vec3 added = arrives * (air.scatters * (air_phase + kBounced) +
                                      air.dust_scatters * (dust_phase + kBounced));
        const vec3 left = exp(-air.loses * between * amount);
        sum += through * added * (1.0 - left) / max(air.loses, vec3(1e-7));
        through *= left;
    }
    return vec4(sum * light, dot(through, vec3(0.2126, 0.7152, 0.0722)));
}
