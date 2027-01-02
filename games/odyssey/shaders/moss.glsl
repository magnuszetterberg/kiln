// Moss with real height: copies of a mesh lie above it like the pages of a book, and each only shows where a shoot reaches up to it.
// Below, moss is a solid cushion that bulges out. Where it grows must be the same as in overgrown.glsl, whose parameters it shares.
uniform float moss = 0.5;
uniform float low = 0.0;
uniform float shade = 0.0;
uniform float wet = -99.0;
uniform float layer = 0.0;    // 0 is the cushion, and 1 the tips of the longest shoots
uniform float tall = 0.022;   // length of shoots in meters
uniform float bulge = 0.030;  // height of cushions in meters

float grown(Place at, vec3 p, float metal, out float cushions) {
    vec3 s1;
    cushions = noise(p * 9.0, s1);
    float patches = noise(p * 1.7 + 4.0);
    float cover = 1.5 * metal + 0.45 * (cushions - 0.5) + 0.8 * (patches - 0.5);
    float grows = at.normal.y * 0.9 - 1.15 + 1.45 * moss;
    if (low > 0.0) grows = max(grows, 0.75 - at.local.y / low);
    if (shade > 0.0) grows = max(grows, shade * (0.25 + 0.75 * dot(at.normal, vec3(-0.5, 0.0, 0.86))) - 0.12 * at.local.y);
    if (moss > 0.0) cover += max(grows, -1.0) + 0.25;
    float soak = wet > -90.0 ? 1.0 - smoothstep(wet - 0.10, wet + 0.16, at.local.y + 0.3 * (patches - 0.5)) : 0.0;
    return cover - 1.2 * soak;
}

float lift(vec3 p) {
    // Land has fewer corners than a stone, too few for small lumps
    float a = noise(p * 9.0), b = moss > 0.0 ? noise(p * 21.0 + 3.0) : 0.5;
    return bulge * (0.15 + 0.65 * a + 0.35 * b);
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    // Bare places have nothing to lift, so the edge of a cushion goes down into what it grows on
    float here = 1.0, cushions;
    if (moss > 0.0) here = smoothstep(0.38, 0.85, grown(at, at.position, 0.0, cushions));
    position += normal * (lift(at.position) * here - 0.004 + layer * tall);
}

void surface(inout Surface s, Place at) {
    // The size of a pixel in meters, also on ground that is seen from the side
    float away = min(length(dFdx(at.position)), length(dFdy(at.position))), metal = s.metallic;
    s.metallic = 0.0;
    s.base_color.a = 0.0;
    // Far away, only the flat moss below is left. Leaving early is what makes this fast enough
    if (away > 0.0068 - 0.0040 * layer || (moss <= 0.0 && metal < 0.12)) return;
    vec3 p = at.position - at.normal * (layer * tall), s1, s2, s3;
    float cushions, cover = grown(at, p, metal, cushions);
    if (cover < 0.30) return;
    float fine = noise(p * 46.0, s2);
    float covered = smoothstep(0.46, 0.66, cover + 0.30 * (fine - 0.5));
    // The shoots lean a little, each group its own way
    float bend = layer * layer * 0.55 * tall;
    vec3 q = p + bend * (vec3(noise(p * 13.0), noise(p * 13.0 + 7.0), noise(p * 13.0 + 15.0)) * 2.0 - 1.0) * 1.6;
    float shoots = noise(q * 235.0, s3), tuft = noise(q * 88.0 + 2.0, s1);
    // Too small to be seen from here: then they are only a thicker cushion
    float small = smoothstep(0.0018, 0.0045, away);
    float reach = mix(0.62 * shoots + 0.38 * tuft + 0.10, 0.50 + 0.25 * tuft, small) * (0.55 + 0.75 * cushions);
    float shape = covered * step(layer * 0.80 + 0.03, reach) * step(0.5, covered);
    s.base_color.a = shape;
    if (shape <= 0.0) return;

    // It is dark between the shoots, and their young tips are light
    float height = clamp(0.20 + 0.62 * layer + 0.35 * (fine - 0.5) + 0.25 * (cushions - 0.5) + 0.25 * (shoots - 0.5), 0.0, 1.0);
    vec3 green = mix(vec3(0.0065, 0.0080, 0.0030), vec3(0.098, 0.112, 0.030), height * height * (3.0 - 2.0 * height));
    green = mix(green, green.g * vec3(1.25, 0.90, 0.36), 0.75 * smoothstep(0.46, 0.78, noise(p * 2.9 + 17.0)));
    // Other kinds of moss, one bluish and one nearly yellow, and needles that fell on it
    green = mix(green, green.g * vec3(0.62, 0.92, 0.46), 0.6 * smoothstep(0.55, 0.75, noise(p * 1.9 + 41.0)));
    green *= 0.75 + 0.5 * noise(p * 0.8 + 9.0);
    // Some send up red stalks with spores
    float stalk = step(0.80, noise(floor(q * 120.0) * 0.37)) * step(0.55, layer) * smoothstep(0.55, 0.75, noise(p * 3.7 + 30.0));
    green = mix(green, vec3(0.16, 0.055, 0.018), 0.7 * stalk * (1.0 - small));
    s.base_color.rgb = green;
    vec3 slope = 0.55 * s3 * (1.0 - small) + 0.40 * s1 + 0.30 * s2;
    s.normal = normalize(at.normal - 0.75 * (slope - dot(slope, at.normal) * at.normal));
    s.roughness = 0.88;
}
