// Things that people have used for years: dust where it can lie, grease where hands were, and edges that got light.
uniform float dust = 0.5;
uniform float wear = 0.5;
uniform float gloss = 0.0;  // plastic without a photo: how smooth it is

void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    float wide = length(fwidth(p));
    float large = noise(p * 7.0), middle = noise(p * 31.0 + 3.0);
    float fine = mix(0.5, noise(p * 420.0), 1.0 - smoothstep(0.0008, 0.003, wide));
    if (gloss > 0.0) s.roughness = mix(0.62, 0.22, gloss);
    // Hands leave smooth and dull places
    s.roughness = clamp(s.roughness + wear * (0.30 * (middle - 0.5) + 0.25 * (large - 0.5)), 0.05, 1.0);
    s.base_color.rgb *= 1.0 + wear * 0.5 * (large - 0.5);
    float up = smoothstep(0.35, 0.95, at.normal.y);
    float lies = dust * up * (0.35 + 0.5 * large + 0.5 * smoothstep(0.52, 0.9, fine));
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.20, 0.175, 0.14), clamp(0.30 * lies, 0.0, 1.0));
    s.roughness = mix(s.roughness, 1.0, clamp(0.7 * lies, 0.0, 1.0));
}
