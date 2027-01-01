// The end of a trunk that somebody has cut: rings of years, and a gray, cracked edge.
void surface(inout Surface s, Place at) {
    float r = length(at.uv) * (1.0 + 0.12 * (noise(at.uv * 14.0) - 0.5));
    float ring = 0.5 + 0.5 * sin(r * 620.0 + 3.0 * noise(at.uv * 30.0));
    float crack = smoothstep(0.93, 0.99, 1.0 - abs(sin(atan(at.uv.y, at.uv.x) * 3.0 + 1.5 * noise(at.uv * 9.0))) * r * 9.0);
    vec3 wood = mix(vec3(0.16, 0.095, 0.045), vec3(0.34, 0.225, 0.12), ring * 0.6 + 0.4 * noise(at.position * 40.0));
    wood = mix(wood, vec3(0.12, 0.11, 0.085), 0.55 * noise(at.position * 11.0));
    s.base_color.rgb = wood * mix(1.0, 0.2, crack);
    s.roughness = 0.85;
}
