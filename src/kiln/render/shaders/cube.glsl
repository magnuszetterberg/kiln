// The direction through the center of a texel of a cube map. Follows the Vulkan specification.
vec3 cube_direction(vec2 texel, uint face, float size) {
    const vec2 p = texel / size * 2.0 - 1.0;
    switch (face) {
        case 0: return normalize(vec3(1.0, -p.y, -p.x));
        case 1: return normalize(vec3(-1.0, -p.y, p.x));
        case 2: return normalize(vec3(p.x, 1.0, p.y));
        case 3: return normalize(vec3(p.x, -1.0, -p.y));
        case 4: return normalize(vec3(p.x, -p.y, 1.0));
        default: return normalize(vec3(-p.x, -p.y, -1.0));
    }
}

// The reverse: where a direction hits a face, from -1 to 1 across it, and the distance along the
// face's axis, which is negative for directions away from it.
vec3 cube_project(vec3 v, uint face) {
    switch (face) {
        case 0: return vec3(-v.z, -v.y, v.x);
        case 1: return vec3(v.z, -v.y, -v.x);
        case 2: return vec3(v.x, v.z, v.y);
        case 3: return vec3(v.x, -v.z, -v.y);
        case 4: return vec3(v.x, -v.y, v.z);
        default: return vec3(-v.x, -v.y, -v.z);
    }
}
