// Rough surfaces reflect so much of the surroundings that the screen shows too little of it.
float screen_reflection_share(float roughness) {
    // A bit less than 0.6, because the G-buffer rounds. Otherwise surfaces with that much would still
    // send rays, for reflections that nobody can see.
    return 1.0 - smoothstep(0.4, 0.599, roughness);
}

// Half of the pixels follow a ray, and the other half in the next frame.
bool has_reflection_ray(ivec2 pixel) {
    return ((pixel.x + pixel.y + int(frame.jitter.z)) & 1) == 0;
}

// Pixels of the depth buffer for one of its small copy, along each side.
const int kDepthTile = 4;

// The pixels with a ray, without gaps between them. The GPU works on many at once, and those without
// a ray would only take up room.
ivec2 pixel_with_ray(ivec2 place) {
    return ivec2(place.x * 2 + ((place.y + int(frame.jitter.z)) & 1), place.y);
}

// Distance from the plane of the camera.
float linear_depth(float depth) {
    return 1.0 / (depth * frame.depth_to_distance.x + frame.depth_to_distance.y);
}
