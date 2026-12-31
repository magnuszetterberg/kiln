// A birch that has lain for years: gray, with rough black cracks, places where the bark came off, and moss on top. Also its curls of bark.
uniform float moss = 0.5;   // must be the same as for the layers of moss.glsl above it
uniform float curls = 0.0;  // 1 for the bark that came off
uniform float size = 5.8;   // length of the trunk in meters

void surface(inout Surface s, Place at) {
    vec3 p = at.position, s1, s2, s3;
    float fine = noise(p * 46.0, s2);
    if (curls > 0.5) {
        // White outside, and the color of skin inside
        bool inside = at.uv.x > 1.5;
        float lines = smoothstep(0.62, 0.70, noise(vec3(at.uv.x * 5.0, at.uv.y * 22.0, p.x * 3.0)));
        vec3 outer = mix(vec3(0.50, 0.46, 0.39), vec3(0.10, 0.075, 0.055), 0.8 * lines), inner = mix(vec3(0.36, 0.185, 0.095), vec3(0.20, 0.095, 0.045), lines);
        s.base_color.rgb = (inside ? inner : outer) * (0.7 + 0.6 * fine);
        s.roughness = 0.7;
        return;
    }
    // Around the trunk, and along it in meters
    float along = at.uv.y * size, a = at.uv.x * size * 6.2832;
    vec2 ring = vec2(cos(a), sin(a));
    // Short dark dashes that go around
    float dashes = noise(vec3(ring * 2.6, along * 150.0)) * 0.62 + noise(vec3(ring * 3.4 + 7.0, along * 37.0)) * 0.5;
    float mark = smoothstep(0.66, 0.73, dashes);
    // Black, rough bark that cracked, more of it toward the roots
    float rough = noise(vec3(ring * 1.5, along * 4.2) + 11.0) + 0.16 * (noise(p * 60.0, s1) - 0.5) + 0.20 * (1.0 - smoothstep(0.2, 1.7, along));
    float crack = smoothstep(0.66, 0.72, rough);
    // Where bark came off, the wood is brown, with a dark edge below the bark that is left
    float off = noise(vec3(ring * 1.2, along * 2.6) + 29.0) + 0.10 * (noise(vec3(ring * 5.0, along * 34.0)) - 0.5);
    float bare = smoothstep(0.615, 0.625, off), edge = smoothstep(0.585, 0.615, off) * (1.0 - bare);
    float rows = noise(vec3(ring * 1.7, along * 60.0) + 3.0, s3);
    vec3 bark = mix(vec3(0.27, 0.25, 0.21), vec3(0.52, 0.49, 0.43), noise(vec3(ring * 1.4, along * 9.0)));
    bark = mix(bark, vec3(0.36, 0.23, 0.15), 0.55 * smoothstep(0.5, 0.75, rows));
    bark = mix(bark, vec3(0.16, 0.19, 0.10), 0.6 * smoothstep(0.45, 0.75, noise(p * 6.0 + 40.0)));
    vec3 color = mix(bark, vec3(0.040, 0.032, 0.026), mark);
    color = mix(color, vec3(0.26, 0.135, 0.070) * (0.6 + 0.8 * rows), bare);
    color = mix(color, vec3(0.62, 0.57, 0.49), 0.7 * edge);
    color = mix(color, vec3(0.030, 0.025, 0.021) * (0.5 + fine), crack);
    s.base_color.rgb = color;
    s.roughness = mix(0.62, 0.92, max(crack, bare));
    vec3 slope = s1 * (0.10 + 0.75 * crack) + s2 * 0.14;
    s.normal = normalize(s.normal - (slope - dot(slope, s.normal) * s.normal));

    // The same places as in moss.glsl
    vec3 lumps;
    float cushions = noise(p * 9.0, lumps), patches = noise(p * 1.7 + 4.0);
    float cover = 0.45 * (cushions - 0.5) + 0.8 * (patches - 0.5) + max(at.normal.y * 0.9 - 1.15 + 1.45 * moss, -1.0) + 0.25;
    float covered = smoothstep(0.42, 0.62, cover + 0.30 * (fine - 0.5));
    vec3 green = mix(vec3(0.010, 0.016, 0.004), vec3(0.120, 0.165, 0.022), smoothstep(0.26, 0.74, 0.5 * cushions + 0.5 * fine));
    s.base_color.rgb = mix(s.base_color.rgb, green, covered);
    s.roughness = mix(s.roughness, 0.92, covered);
    vec3 soft = 0.30 * lumps + 0.34 * s2;
    s.normal = normalize(mix(s.normal, at.normal - (soft - dot(soft, at.normal) * at.normal), covered));
}
