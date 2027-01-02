// Painted metal that people have used: chips down to the metal, scratches, grease from hands, and dust on what faces up.
uniform float chips = 0.4;
uniform float dust = 0.3;
uniform float gray = 0.0;    // 1 for the dust of the moon

void surface(inout Surface s, Place at) {
    // Turned, because in line with its grid, noise looks like squares
    const mat3 turn = mat3(0.36, 0.48, -0.80, -0.80, 0.60, 0.0, 0.48, 0.64, 0.60);
    vec3 p = turn * at.local;
    float wide = length(fwidth(p)), close = 1.0 - smoothstep(0.0008, 0.0035, wide);
    vec3 s1, s2;
    float large = noise(p * 3.1 + 2.0), middle = noise(p * 17.0, s1), small = noise(p * 71.0 + 5.0, s2), fine = mix(0.5, noise(p * 310.0), close);
    vec3 color = s.base_color.rgb * (0.90 + 0.14 * large + 0.05 * (small - 0.5));
    // Paint is not quite flat
    s2 = s2 * turn;
    s.normal = normalize(s.normal - 0.010 * (s2 - dot(s2, s.normal) * s.normal) * close);
    // Chips are small, lie in groups where things hit it, and have a dark rim of primer
    float hits = smoothstep(0.50, 0.78, noise(p * 2.3 + 21.0) + 0.10 * (middle - 0.5)), speck = 0.44 * noise(p * 41.0 + 9.0) + 0.33 * noise(p.zxy * 97.0 + 4.0) + 0.23 * noise(p.yzx * 223.0);
    float edge = 0.775 - 0.15 * chips * (0.25 + 1.5 * hits), seen = 1.0 - smoothstep(0.004, 0.014, wide);
    float gone = smoothstep(edge, edge + 0.018, speck) * seen, under = smoothstep(edge - 0.022, edge - 0.004, speck) * seen;
    // Long scratches in two directions
    float scratch = smoothstep(0.80, 0.86, noise(vec3(p.x * 9.0 + p.y * 130.0, p.y * 9.0 + p.z * 150.0, p.z * 9.0 - p.x * 120.0))) * step(0.60, noise(p * 4.3 + 11.0)) * close;
    color = mix(color, vec3(0.16, 0.14, 0.12), 0.75 * under);
    color = mix(color, vec3(0.30, 0.29, 0.275), gone);
    color = mix(color, color * 1.35 + 0.02, 0.5 * scratch);
    s.metallic = mix(s.metallic, 0.9, gone);
    float grease = smoothstep(0.45, 0.80, 0.6 * large + 0.4 * middle);
    s.roughness = clamp(mix(s.roughness, 0.50, gone) + 0.10 * (small - 0.5) - 0.10 * grease, 0.12, 1.0);
    float lies = dust * (0.25 + 0.75 * smoothstep(0.2, 0.9, at.normal.y)) * (0.35 + 0.65 * smoothstep(0.35, 0.75, 0.5 * large + 0.5 * middle));
    color = mix(color, mix(vec3(0.13, 0.115, 0.09), vec3(0.115, 0.113, 0.110), gray), clamp(0.45 * lies, 0.0, 1.0));
    s.roughness = mix(s.roughness, 0.95, clamp(lies, 0.0, 1.0));
    s.base_color.rgb = color;
}
