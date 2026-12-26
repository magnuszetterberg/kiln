// Include after frame.glsl.

// The share of the light from a point that gets through the fog to the camera.
float fog_share(vec3 position) {
    if (frame.fog_color_density.w <= 0.0) return 1.0;
    const vec3 offset = position - frame.camera_position.xyz;
    // The density changes exponentially along the way, which has an exact sum.
    const float thinner = frame.fog_shape.y;
    const float at_camera =
        frame.fog_color_density.w *
        exp(-clamp((frame.camera_position.y - frame.fog_shape.x) * thinner, -20.0, 50.0));
    const float change = offset.y * thinner;
    const float average = abs(change) > 1e-3 ? (1.0 - exp(-change)) / change : 1.0;
    return exp(-min(at_camera * average * length(offset), 50.0));
}
