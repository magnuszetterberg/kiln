// Old red paint under a clear coat: gaps between the doors, road dirt on what is low and behind the wheels, and dust on top.
uniform float door = 0.0;  // 1 for the driver's door, whose middle is its hinge

float gap(float x, float middle) { return 1.0 - smoothstep(0.0016, 0.0016 + max(fwidth(x), 0.0006), abs(x - middle)); }

void surface(inout Surface s, Place at) {
    // Meters from the middle of the car: X to the right, Y up, and Z back
    vec3 p = at.local + door * vec3(-0.90, 0.0, -0.55);
    float side = step(0.72, abs(p.x)) * step(p.y, 0.965);
    float line = side * step(0.27, p.y) * max(step(0.0, p.x) * max(gap(p.z, 0.425), gap(p.z, -0.555)), gap(p.z, 1.235 - 0.25 * smoothstep(0.62, 0.40, p.y)));
    line = max(line, side * step(0.43, p.z) * step(p.z, 1.24) * gap(p.y, 0.272));
    line = max(line, step(abs(p.x), 0.74) * step(0.9, p.y) * gap(p.z, -0.99));
    line = max(line, step(2.0, p.z) * step(abs(p.x), 0.66) * max(gap(p.y, 0.56), 0.0));
    // A lid over the tank
    vec2 lid = abs(vec2(p.z - 1.66, p.y - 0.80)) - vec2(0.062);
    line = max(line, side * step(0.0, p.x) * gap(length(max(lid, 0.0)) + min(max(lid.x, lid.y), 0.0) - 0.012, 0.0));
    float large = noise(p * 3.1), fine = 0.5 * noise(p * 23.0 + 7.0 + 0.8 * noise(p.zxy * 11.0)) + 0.3 * noise(p.yzx * 57.0) + 0.2 * noise(p.zxy * 131.0), flakes = noise(p * 900.0);
    float wide = length(fwidth(p));
    s.base_color.rgb *= 0.92 + 0.16 * large + 0.10 * (flakes - 0.5) * (1.0 - smoothstep(0.0006, 0.002, wide));
    // What the wheels throw up
    float low = 1.0 - smoothstep(0.26, 0.60, p.y + 0.16 * (large - 0.5) + 0.05 * (fine - 0.5));
    float behind = exp(-pow((p.z + 0.80) / 0.20, 2.0)) + exp(-pow((p.z - 1.78) / 0.22, 2.0)) + 0.9 * smoothstep(1.95, 2.2, p.z);
    float mud = clamp(low * (0.50 + 0.5 * fine) + 0.55 * behind * (1.0 - smoothstep(0.35, 0.85, p.y + 0.2 * (fine - 0.5))), 0.0, 1.0) * smoothstep(0.25, 0.65, 0.5 * large + 0.5 * fine + 0.35 * low);
    float dust = 0.16 * smoothstep(0.6, 1.0, at.normal.y) * (0.5 + large);
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.105, 0.082, 0.056) * (0.7 + 0.6 * fine), clamp(0.85 * mud + dust, 0.0, 0.95));
    s.metallic *= 1.0 - clamp(mud * 1.5 + dust, 0.0, 1.0);
    s.roughness = mix(s.roughness, 0.95, clamp(mud * 1.3 + dust, 0.0, 1.0));
    s.base_color.rgb *= 1.0 - 0.94 * line;
    s.roughness = mix(s.roughness, 1.0, line);
}
