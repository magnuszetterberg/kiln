// Stores a direction in two numbers by unfolding an octahedron (Cigolle et al. 2014).
vec2 encode_direction(vec3 direction) {
    const vec3 v = direction / (abs(direction.x) + abs(direction.y) + abs(direction.z));
    const vec2 signs = vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0);
    return v.z >= 0.0 ? v.xy : (1.0 - abs(v.yx)) * signs;
}

vec3 decode_direction(vec2 encoded) {
    vec3 v = vec3(encoded, 1.0 - abs(encoded.x) - abs(encoded.y));
    const float fold = max(-v.z, 0.0);
    v.x += v.x >= 0.0 ? -fold : fold;
    v.y += v.y >= 0.0 ? -fold : fold;
    return normalize(v);
}
