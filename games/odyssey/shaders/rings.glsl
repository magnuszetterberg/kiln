// The end of a trunk that somebody has cut: rings of years, and a gray, cracked edge.
void surface(inout Surface s, Place at) {
    float r = length(at.uv) * (1.0 + 0.12 * (noise(at.uv * 14.0) - 0.5));
    float ring = 0.5 + 0.5 * sin(r * 620.0 + 3.0 * noise(at.uv * 30.0));
    // Cracks run from the middle, each as wide as a pencil line, and end before the bark
    float turn = atan(at.uv.y, at.uv.x) * 2.5 + 0.9 * noise(at.uv * 11.0) + 0.3 * noise(at.uv * 60.0);
    float crack = (1.0 - smoothstep(0.0012, 0.0042, abs(sin(turn)) * r / 2.5)) * (1.0 - smoothstep(0.10, 0.27, r + 0.12 * random(vec2(floor(turn / 3.14159), 1.0))));
    vec3 wood = mix(vec3(0.16, 0.095, 0.045), vec3(0.34, 0.225, 0.12), ring * 0.6 + 0.4 * noise(at.position * 40.0));
    wood = mix(wood, vec3(0.12, 0.11, 0.085), 0.55 * noise(at.position * 11.0));
    // It was cut long ago: gray from the rain, darker toward the bark, with algae on a part of it
    float photo = noise(at.position * 8.0 + 2.0), fine = noise(vec3(at.uv * 130.0, 5.0));
    wood = mix(wood, vec3(dot(wood, vec3(0.33))) * vec3(1.02, 0.98, 0.90), 0.62) * (0.55 + 0.35 * fine + 0.25 * photo);
    wood *= 1.0 - 0.45 * smoothstep(0.10, 0.30, r);
    wood = mix(wood, vec3(0.040, 0.050, 0.020), 0.75 * smoothstep(0.48, 0.72, photo + 0.25 * fine));
    s.base_color.rgb = wood * mix(1.0, 0.25, crack);
    s.roughness = 0.85;
}
