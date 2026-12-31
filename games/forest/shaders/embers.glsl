// Wood that burns: black, with a glow in its cracks that breathes.
void surface(inout Surface s, Place at) {
    vec3 p = at.position * 26.0;
    float cracks = 1.0 - abs(noise(p) * 2.0 - 1.0), heat = noise(at.position * 7.0 + vec3(0, -at.time * 0.35, 0));
    float glow = smoothstep(0.72, 0.98, cracks) * smoothstep(0.32, 0.62, heat);
    s.base_color.rgb = mix(vec3(0.012), vec3(0.16, 0.15, 0.14), 0.6 * smoothstep(0.55, 0.8, noise(p * 0.7 + 9.0)) * step(0.3, at.normal.y));
    s.roughness = 0.95;
    s.emissive = vec3(4.5, 0.75, 0.06) * glow + vec3(0.45, 0.05, 0.003) * smoothstep(0.45, 0.8, heat);
}
