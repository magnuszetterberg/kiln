// Include after frame.glsl.

// The integral of exp(-clamp(x, -20.0, 50.0)), which is how thick fog is at x / falloff meters above
// its height. Limits on anything else than x would not fit together high above the fog.
float thinning(float x) {
    if (x < -20.0) return exp(20.0) * (x + 19.0);
    if (x > 50.0) return exp(-50.0) * (x - 51.0);
    return -exp(-x);
}

// How much fog a straight way from the camera has passed after some meters, without clouds of dust.
// Rise is how much higher it ends. The density changes exponentially, which has an exact sum.
float fog_along(float rise, float way) {
    const float start = (frame.camera_position.y - frame.fog_shape.x) * frame.fog_shape.y;
    const float change = rise * frame.fog_shape.y;
    if (abs(change) < 0.01) {
        return frame.fog_color_density.w * exp(-clamp(start + 0.5 * change, -20.0, 50.0)) * way;
    }
    return frame.fog_color_density.w * (thinning(start + change) - thinning(start)) / change * way;
}

// The share of the light from a point that gets through the fog to the camera.
float fog_share(vec3 position) {
    if (frame.fog_color_density.w <= 0.0) return 1.0;
    const vec3 offset = position - frame.camera_position.xyz;
    return exp(-min(fog_along(offset.y, length(offset)), 50.0));
}
