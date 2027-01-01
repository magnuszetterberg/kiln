// Clouds in front of the land, for a camera that is above or inside of them. Include after
// air_view.glsl.
#ifndef CLOUDS_BINDING
#define CLOUDS_BINDING 25
#endif
layout(set = 0, binding = CLOUDS_BINDING) uniform texture2D clouds;

// Puts the clouds between the camera and something in front of it.
vec3 behind_clouds(vec3 light, vec2 pixel) {
    // They come from several frames, so they are not moved by the jitter of this one.
    const vec2 uv = (pixel - frame.jitter.xy) / frame.target_size;
    const vec4 found = textureLod(sampler2D(clouds, sky_sampler), uv, 0.0);
    return light * found.a + found.rgb;
}

// Whether clouds can be between the camera and a place.
bool is_below_clouds(vec3 position) {
    if (frame.air_sun.w <= 0.0 || frame.clouds.x <= 0.0 ||
        frame.camera_position.y <= frame.clouds.y) {
        return false;
    }
    const vec3 offset = (position - frame.camera_position.xyz) * 0.001;
    const float away = length(offset);
    const float top = frame.clouds.y + frame.clouds.z;
    if (frame.camera_position.y <= top) {
        // The image of the clouds has half the size of the picture. At the edges of what is close,
        // such as a cockpit, it shows those behind it.
        const float kClose = 0.03;
        return away > kClose;
    }
    const float enters =
        to_ball(eye_radius(), offset.y / away, kGroundRadius + height_of(top), true);
    return enters > 0.0 && away > enters;
}
