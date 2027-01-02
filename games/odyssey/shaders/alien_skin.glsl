// The skin of somebody from elsewhere: green and gray, darker on the back, with spots, veins, pores, and fine folds
uniform float who = 0.0;   // gives each of them skin of their own

void surface(inout Surface s, Place at) {
    // Turned, because in line with its grid, noise looks like squares
    const mat3 turn = mat3(0.36, 0.48, -0.80, -0.80, 0.60, 0.0, 0.48, 0.64, 0.60);
    vec3 p = turn * at.local + who * 7.3;
    vec3 s1, s2, s3;
    float wide = noise(p * 7.0), spots = clouds(p * 26.0, 3), pores = noise(p * 430.0, s1), folds = noise(p * vec3(34.0, 210.0, 60.0), s2);
    vec3 color = mix(vec3(0.050, 0.092, 0.050), vec3(0.110, 0.158, 0.088), smoothstep(0.30, 0.70, wide));
    // Dark spots on top and behind, as toads have them
    float back = smoothstep(-0.35, 0.75, at.normal.y * 0.75 + 0.15);
    color = mix(color, vec3(0.014, 0.028, 0.016), 0.85 * smoothstep(0.52, 0.66, spots) * (0.35 + 0.65 * back));
    color = mix(color, vec3(0.165, 0.165, 0.105), 0.45 * (1.0 - back));
    // Veins: where two kinds of noise are in the middle
    float vein = smoothstep(0.045, 0.0, abs(noise(p * 15.0 + 31.0) - 0.5)) * smoothstep(0.45, 0.65, noise(p * 6.0 + 3.0));
    color = mix(color, vec3(0.025, 0.060, 0.072), 0.6 * vein);
    color *= 0.86 + 0.28 * pores;
    s.base_color.rgb = color * (0.9 + 0.2 * random(vec2(who, 3.0)));
    // A little wet, and less so in the folds
    s.roughness = clamp(0.40 + 0.22 * (spots - 0.5) + 0.18 * (folds - 0.5), 0.25, 0.8);
    float pixel = length(fwidth(at.local));
    vec3 bump = s1 * turn * 0.05 * (1.0 - smoothstep(0.0006, 0.002, pixel)) + s2 * turn * 0.10 * (1.0 - smoothstep(0.002, 0.008, pixel));
    s.normal = normalize(s.normal - (bump - dot(bump, s.normal) * s.normal));
}
