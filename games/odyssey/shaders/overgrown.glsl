// Moss that grows over stones, trunks, roofs, and the ground, and water that makes them dark. What is below comes from photos.
uniform float moss = 0.5;    // how much of what faces up is under moss: 0 is nothing, and 1 also takes what is steep
uniform float low = 0.0;     // trunks: how many meters it climbs from the ground
uniform float shade = 0.0;   // trunks: how much grows on the side without sun
uniform float wet = -99.0;   // everything below this height in the mesh is wet
uniform float planks = 0.0;  // width of upright boards in meters

void bump(inout vec3 normal, vec3 slope, float amount) {
    normal = normalize(normal - amount * (slope - dot(slope, normal) * normal));
}

void surface(inout Surface s, Place at) {
    vec3 p = at.position, s1, s2, s3, s4;
    float wide = length(fwidth(p));
    if (planks > 0.0) {
        float across = abs(at.normal.y) > 0.8 ? 0.5 : at.uv.x / planks;
        float gap = abs(fract(across) - 0.5) * 2.0;
        s.base_color.rgb *= (0.75 + 0.5 * random(vec2(floor(across), 3.0))) * mix(1.0, 0.25, smoothstep(0.90, 0.97, gap));
    }
    float cushions = noise(p * 9.0, s1), patches = noise(p * 1.7 + 4.0);
    float up = at.normal.y;
    // The ground says with its metal how much moss there is, since nothing here is of metal
    float cover = 1.5 * s.metallic + 0.45 * (cushions - 0.5) + 0.8 * (patches - 0.5);
    float grows = up * 0.9 - 1.15 + 1.45 * moss;
    if (low > 0.0) grows = max(grows, 0.75 - at.local.y / low);
    if (shade > 0.0) grows = max(grows, shade * (0.25 + 0.75 * dot(at.normal, vec3(-0.5, 0.0, 0.86))) - 0.12 * at.local.y);
    if (moss > 0.0) cover += max(grows, -1.0) + 0.25;
    s.metallic = 0.0;
    float fine = noise(p * 46.0, s2);
    float soak = wet > -90.0 ? 1.0 - smoothstep(wet - 0.10, wet + 0.16, at.local.y + 0.3 * (patches - 0.5)) : 0.0;
    float covered = smoothstep(0.42, 0.62, cover + 0.30 * (fine - 0.5) - 1.2 * soak);
    // Wet stone is dark and shines
    s.base_color.rgb *= mix(1.0, 0.42, soak);
    s.roughness = mix(s.roughness, 0.16 + 0.2 * s.roughness, soak);
    if (covered <= 0.0) return;

    float near_ = 1.0 - smoothstep(0.004, 0.016, wide), close = 1.0 - smoothstep(0.0012, 0.005, wide);
    float tufts = 0.5, threads = 0.5;
    vec3 normal = normalize(mix(s.normal, at.normal, covered));
    bump(normal, s1, 0.30 * covered);
    bump(normal, s2, 0.34 * covered * (0.3 + 0.7 * near_));
    if (near_ > 0.0) {
        tufts = mix(0.5, noise(p * 150.0, s3), near_);
        bump(normal, s3, 0.42 * covered * near_);
    }
    if (close > 0.0) {
        threads = mix(0.5, noise(p * 420.0, s4), close);
        bump(normal, s4, 0.40 * covered * close);
    }
    // Young tips are light, and it is dark between the cushions. Dry patches are brown
    float height = 0.34 * cushions + 0.28 * fine + 0.22 * tufts + 0.16 * threads;
    vec3 green = mix(vec3(0.0085, 0.0105, 0.0040), vec3(0.082, 0.094, 0.025), smoothstep(0.26, 0.74, height));
    green = mix(green, green.g * vec3(1.25, 0.90, 0.36), 0.75 * smoothstep(0.46, 0.78, noise(p * 2.9 + 17.0)));
    // Other kinds of moss, one bluish and one nearly yellow, and needles that fell on it
    green = mix(green, green.g * vec3(0.62, 0.92, 0.46), 0.6 * smoothstep(0.55, 0.75, noise(p * 1.9 + 41.0)));
    green *= 0.75 + 0.5 * noise(p * 0.8 + 9.0);
    // Light goes a little way into it, so its edges are bright
    float edge = 1.0 - clamp(dot(normal, at.view), 0.0, 1.0);
    green *= 1.0 + 0.9 * edge * edge;
    s.base_color.rgb = mix(s.base_color.rgb, green, covered);
    s.roughness = mix(s.roughness, 0.92, covered);
    s.normal = normalize(mix(s.normal, normal, covered));
}
