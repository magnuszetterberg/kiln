// What a lens and a shutter do to the picture. Include after frame.glsl, and after declaring
// depth_buffer and velocity_buffer.

const int kTile = 16;  // pixels of the finished picture

// How large a point at this depth looks because it is out of focus: the radius of a disk, as a share
// of the height of the picture. Negative in front of the focus.
float blur_radius(float depth) {
    const float per_distance = depth * frame.depth_to_distance.x + frame.depth_to_distance.y;
    return clamp(frame.lens.x * (1.0 - frame.lens.y * per_distance), -frame.lens.z, frame.lens.z);
}

// How far a pixel moves while the shutter is open, as a share of the picture.
vec2 exposed_motion(ivec2 pixel) {
    vec2 motion;
    if (texelFetch(depth_buffer, pixel, 0).r > 0.0) {
        motion = texelFetch(velocity_buffer, pixel, 0).rg;
    } else {
        // Behind everything is the sky, which only moves when the camera turns.
        const vec2 place = vec2(pixel) + 0.5;
        const vec3 direction = world_position(place, 0.5) - frame.camera_position.xyz;
        const vec4 clip = frame.previous_view_projection * vec4(direction, 0.0);
        motion = clip.w > 0.0 ? (place - frame.jitter.xy) / frame.target_size -
                                    (clip.xy / clip.w * vec2(0.5, -0.5) + 0.5)
                              : vec2(0.0);
    }
    motion *= frame.lens.w;
    // No longer than two tiles to each side, because further away nobody looks for it.
    const vec2 pixels = motion * frame.output_size_bloom.xy;
    return motion * min(1.0, 4.0 * float(kTile) / max(length(pixels), 1e-3));
}
