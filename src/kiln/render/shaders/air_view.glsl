// Reads the images of the air. Include after air.glsl, with AIR_SAMPLER.
layout(set = 0, binding = 24) uniform texture2D sky_view;
layout(set = 0, binding = 26) uniform texture2D air_through;

vec3 light_through_air(float radius, float up) {
    if (radius > kTopRadius) {
        // Nothing is lost on the way to the air.
        const float enters = to_ball(radius, up, kTopRadius, true);
        if (enters <= 0.0) return vec3(1.0);
        up = (radius * up + enters) / kTopRadius;
        radius = kTopRadius;
    }
    if (to_ball(radius, up, kGroundRadius, true) > 0.0) return vec3(0.0);
    return textureLod(sampler2D(air_through, AIR_SAMPLER),
                      to_texel(through_place(radius, up), kThroughSize), 0.0).rgb;
}

// The sky without clouds, the sun, and stars.
vec3 clear_sky(vec3 direction) {
    return textureLod(sampler2D(sky_view, AIR_SAMPLER),
                      to_texel(view_place(direction, eye_radius()), kViewSize), 0.0).rgb;
}
