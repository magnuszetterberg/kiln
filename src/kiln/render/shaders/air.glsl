// The air of the Earth and the light in it (Hillaire 2020). Distances are in kilometers. Include
// after frame.glsl. Must match assets/air.cpp.
#ifndef AIR
#define AIR
const float kGroundRadius = 6360.0;
const float kTopRadius = 6460.0;

struct Air {
    vec3 scatters;       // light per kilometer, by the air itself
    float dust_scatters;
    vec3 loses;          // all light that does not go on
};

Air air_at(float height) {
    const float air = exp(-height / 8.0);
    const float dust = frame.air_sunlight.w * exp(-height / 1.2);
    const float ozone = max(0.0, 1.0 - abs(height - 25.0) / 15.0);
    const vec3 scatters = air * vec3(0.005802, 0.013558, 0.0331);
    return Air(scatters, dust * 0.003996,
               scatters + dust * 0.00444 + ozone * vec3(0.00065, 0.001881, 0.000085));
}

// The distance to the outside of a ball around the middle of the Earth, or to its near side with
// first. Negative if it is not hit.
float to_ball(float radius, float up, float ball, bool first) {
    const float inside = radius * radius * (up * up - 1.0) + ball * ball;
    if (inside < 0.0) return -1.0;
    return -radius * up + (first ? -sqrt(inside) : sqrt(inside));
}

// Images have the exact value of the edges in the middle of their outermost texels.
vec2 from_texel(uvec2 texel, vec2 size) { return vec2(texel) / (size - 1.0); }
vec2 to_texel(vec2 place, vec2 size) { return (0.5 + clamp(place, 0.0, 1.0) * (size - 1.0)) / size; }

// Where light through all air above is stored, for a distance from the middle of the Earth and the
// cosine of the angle to straight up (Bruneton and Neyret 2008).
const vec2 kThroughSize = vec2(256.0, 64.0);
vec2 through_place(float radius, float up) {
    const float whole = sqrt(kTopRadius * kTopRadius - kGroundRadius * kGroundRadius);
    const float level = sqrt(max(radius * radius - kGroundRadius * kGroundRadius, 0.0));
    const float way = max(to_ball(radius, up, kTopRadius, false), 0.0);
    const float shortest = kTopRadius - radius;
    return vec2((way - shortest) / (level + whole - shortest), level / whole);
}

// Light from the sky is stored by direction, relative to the sun, with most texels at the horizon.
const vec2 kViewSize = vec2(192.0, 128.0);
float horizon_dip(float radius) { return acos(clamp(kGroundRadius / radius, 0.0, 1.0)); }
vec2 view_place(vec3 direction, float radius) {
    const float height = asin(clamp(direction.y, -1.0, 1.0)) + horizon_dip(radius);
    const float down = height < 0.0 ? -1.0 : 1.0;
    const vec2 flat_sun = normalize(frame.air_sun.xz + vec2(1e-6, 0.0));
    const vec2 flat_view = normalize(direction.xz + vec2(1e-6, 0.0));
    const float side = acos(clamp(dot(flat_sun, flat_view), -1.0, 1.0)) / kPi;
    return vec2(side, 0.5 + 0.5 * down * sqrt(abs(height) / (0.5 * kPi)));
}
vec3 view_direction(vec2 place, float radius) {
    const float v = place.y * 2.0 - 1.0;
    const float height =
        clamp(sign(v) * v * v * 0.5 * kPi - horizon_dip(radius), -0.5 * kPi, 0.5 * kPi);
    const vec2 flat_sun = normalize(frame.air_sun.xz + vec2(1e-6, 0.0));
    const float side = place.x * kPi;
    const vec2 around = flat_sun * cos(side) + vec2(-flat_sun.y, flat_sun.x) * sin(side);
    return vec3(around.x * cos(height), sin(height), around.y * cos(height));
}

// Above the sea, in kilometers.
float height_of(float y) { return (y - frame.cloud_step.z) * 0.001; }
float eye_height() { return max(height_of(frame.camera_position.y), 0.001); }
float eye_radius() { return kGroundRadius + eye_height(); }
// From 0 where the sky has the color of the air, to 1 where it is black.
float in_space() { return smoothstep(30.0, 100.0, eye_height()); }
#endif
