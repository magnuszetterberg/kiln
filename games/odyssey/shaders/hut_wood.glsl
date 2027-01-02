// Sawn boards that have been outside for a hundred years. Each has its own color, rain washes paint away from below, and where it is
// gone, the wood is gray. tools/surfaces.py writes the number of each board into whole steps of 16 in the places on the photo
uniform float paint = 1.0;  // 0 is wood without paint
uniform float flakes = 0.3;
uniform float base = 0.5;   // height where the rain splashes
uniform float ends = 0.0;   // firewood: its ends have rings
uniform float lit = 0.0;

void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    vec2 number = floor(at.uv / 16.0), on = at.uv - 16.0 * number;
    float own = random(number + 3.0), other = random(number.yx + 11.0);
    float wide = length(fwidth(p));
    // Along the board, things are long
    float streaks = noise(vec3(on.x * 55.0, on.y * 2.2, own * 50.0)), spots = noise(vec3(on.x * 30.0, on.y * 7.0, own * 90.0 + 5.0));
    float fine = mix(0.5, noise(vec3(on.x * 420.0, on.y * 16.0, own * 20.0)), 1.0 - smoothstep(0.0008, 0.0035, wide));
    vec3 gray = mix(vec3(0.115, 0.105, 0.092), vec3(0.235, 0.215, 0.190), 0.55 * streaks + 0.45 * fine) * (0.8 + 0.4 * own);
    s.base_color.rgb *= (0.78 + 0.44 * own) * (0.80 + 0.28 * streaks + 0.12 * fine);
    s.base_color.rgb *= mix(vec3(1.0), vec3(1.10, 0.93, 0.86), other - 0.5);
    if (paint > 0.0) {
        float low = 1.0 - smoothstep(base, base + 0.75, p.y + 0.25 * (streaks - 0.5));
        float gone = smoothstep(0.62, 0.74, 0.34 * streaks + 0.30 * spots + 0.20 * fine + 0.10 * other + 0.55 * flakes + 0.22 * low - 0.05);
        s.base_color.rgb = mix(s.base_color.rgb, gray, 0.85 * gone);
        s.roughness = mix(s.roughness, 0.95, gone);
        // What splashes up from the ground, and algae on the lowest part
        float dirt = low * smoothstep(0.25, 0.75, 0.6 * spots + 0.4 * noise(p * 5.0));
        s.base_color.rgb = mix(s.base_color.rgb, vec3(0.045, 0.048, 0.030), 0.55 * dirt);
    }
    if (ends > 0.0 && abs(at.normal.z) > 0.8) {
        // Rings around a middle that lies beside the piece, because the wood is split, and cracks from it
        vec2 q = on + vec2(0.02 + 0.03 * own, 0.02) - fract(vec2(own, other) * 7.0) * 0.02;
        float r = length(q) * (1.0 + 0.05 * noise(vec3(q * 30.0, own * 9.0)));
        float ring = 0.5 + 0.5 * sin(r * 1500.0 + 9.0 * own);
        ring = mix(0.5, ring, 1.0 - smoothstep(0.0010, 0.0030, wide));
        vec3 cut = mix(vec3(0.36, 0.25, 0.145), vec3(0.22, 0.14, 0.075), ring) * (0.55 + 0.7 * other);
        s.base_color.rgb = mix(cut, vec3(0.16, 0.145, 0.125), 0.35 + 0.4 * own) * (0.75 + 0.5 * spots);
        s.roughness = 0.95;
    }
}
