// The white bark of a birch, with dark lines across, cracks near the ground, and moss at its foot.
void surface(inout Surface s, Place at) {
    vec3 p = at.local, slope, s1;
    float lines = noise(vec3(p.xz * 9.0, p.y * 95.0)), where_ = noise(vec3(p.xz * 14.0, p.y * 24.0) + 3.0);
    float mark = smoothstep(0.66, 0.76, 0.55 * lines + 0.6 * where_);
    float old = 1.0 - smoothstep(0.2, 1.6, p.y + 1.1 * (noise(vec3(p.xz * 16.0, p.y * 3.0), s1) - 0.5));
    mark = max(mark, old * smoothstep(0.35, 0.6, noise(vec3(p.xz * 34.0, p.y * 7.0), slope)));
    vec3 bark = mix(vec3(0.46, 0.42, 0.36), vec3(0.62, 0.59, 0.54), noise(p * vec3(6.0, 2.0, 6.0)));
    s.base_color.rgb = mix(bark, vec3(0.030, 0.025, 0.020), mark);
    s.roughness = mix(0.55, 0.9, mark);
    s.normal = normalize(s.normal - 0.25 * old * (slope - dot(slope, s.normal) * s.normal));
    float fluff = noise(at.position * 60.0, s1);
    float moss = smoothstep(0.45, 0.65, 0.95 - p.y * 1.1 + 0.5 * (noise(at.position * 5.0) - 0.5) + 0.3 * (fluff - 0.5));
    s.base_color.rgb = mix(s.base_color.rgb, mix(vec3(0.012, 0.018, 0.004), vec3(0.11, 0.155, 0.022), fluff), moss);
    s.roughness = mix(s.roughness, 0.92, moss);
    s.normal = normalize(s.normal - 0.35 * moss * (s1 - dot(s1, s.normal) * s.normal));
}
