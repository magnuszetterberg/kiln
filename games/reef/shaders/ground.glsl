// The sea floor: sand with ripples in the channels, and rock with a crust of many colors on the reef.
uniform float sand_level = -9.7;

float lump(vec3 p) { return 0.6 * noise(p) + 0.4 * noise(p * 2.3 + 5.0); }

float cells(vec3 p, out float who) {
    vec3 cell = floor(p - 0.5);
    float best = 9.0;
    for (int i = 0; i < 8; ++i) {
        vec3 c = cell + vec3(i & 1, (i >> 1) & 1, i >> 2);
        vec3 gap = c + 0.25 + 0.5 * vec3(random(c), random(c + 31.7), random(c + 77.1)) - p;
        float d = dot(gap, gap);
        if (d < best) { best = d; who = random(c + 11.0); }
    }
    return sqrt(best);
}

float ripples(vec2 p) {
    vec2 q = p + 0.35 * vec2(noise(p * 0.9), noise(p * 0.9 + 40.0)) + 1.2 * noise(p * 0.21);
    float a = sin(q.x * 21.0 + 2.5 * sin(q.y * 1.1) + 3.0 * noise(q * 0.8));
    return 0.5 + 0.5 * a * (1.0 - 0.3 * a);
}

float rock_height(vec3 p) {
    float who;
    // Old limestone: lumps, holes that something once lived in, and turf of short algae
    float holes = smoothstep(0.16, 0.42, cells(p * 9.0 + 0.8 * noise(p * 14.0), who));
    float turf = 0.6 * noise(p * vec3(150.0, 60.0, 150.0)) + 0.4 * noise(p * 330.0);
    return 0.50 * lump(p * 5.0) + 0.22 * holes + 0.20 * noise(p * 38.0 + 2.0 * noise(p * 11.0)) + 0.16 * turf;
}

void surface(inout Surface s, Place at) {
    vec3 p = at.position;
    float wide = length(fwidth(p));
    float detail = 1.0 - smoothstep(0.006, 0.05, wide);
    float steep = 1.0 - at.normal.y;
    float rocky = smoothstep(0.35, 0.62, steep * 2.1 + clamp((p.y - sand_level - 0.35) * 0.55, 0.0, 1.0) + 0.5 * (lump(p * 1.3) - 0.5));

    // Sand
    float grain = noise(p.xz * 420.0) * detail;
    float r = ripples(p.xz);
    vec3 sand = mix(vec3(0.62, 0.55, 0.42), vec3(0.83, 0.78, 0.66), 0.35 + 0.45 * r + 0.2 * noise(p.xz * 1.1));
    sand *= 0.9 + 0.25 * (grain - 0.5);
    sand = mix(sand, vec3(0.75, 0.45, 0.42), 0.35 * smoothstep(0.86, 0.95, noise(p.xz * 60.0)) * detail);  // bits of shell

    // Rock, with patches of algae, sponge, and young coral
    float who = 0.0;
    float patch_ = cells(p * 4.2 + 1.3 * lump(p * 5.0) + 0.45 * noise(p * 23.0), who);
    vec3 crust;
    if (who < 0.22) crust = vec3(0.50, 0.13, 0.30);       // pink coralline algae
    else if (who < 0.38) crust = vec3(0.36, 0.10, 0.42);  // purple
    else if (who < 0.52) crust = vec3(0.62, 0.23, 0.05);  // orange sponge
    else if (who < 0.66) crust = vec3(0.16, 0.30, 0.08);  // green algae
    else if (who < 0.78) crust = vec3(0.10, 0.30, 0.30);  // teal
    else if (who < 0.88) crust = vec3(0.58, 0.42, 0.10);  // mustard
    else crust = vec3(0.45, 0.07, 0.07);                  // red
    float bare = smoothstep(0.35, 0.75, patch_ + 0.35 * noise(p * 9.0));
    vec3 rock = mix(crust, vec3(0.26, 0.21, 0.15), bare);
    float h = 0.5;
    if (detail > 0.01) {
        float e = 0.008;
        vec3 q = p;
        float here, x, y, z;
        if (rocky > 0.5) {
            here = rock_height(q); x = rock_height(q + vec3(e, 0, 0)); y = rock_height(q + vec3(0, e, 0)); z = rock_height(q + vec3(0, 0, e));
            vec3 change = vec3(x, y, z) - here;
            change -= dot(change, s.normal) * s.normal;
            s.normal = normalize(s.normal - change * 2.6 * detail);
            h = here;
        } else {
            here = ripples(q.xz); x = ripples(q.xz + vec2(e, 0)); z = ripples(q.xz + vec2(0, e));
            s.normal = normalize(s.normal - vec3(x - here, 0, z - here) * 1.5 * detail - 0.12 * detail * vec3(noise(p.xz * 380.0) - 0.5, 0, noise(p.xz * 380.0 + 9.0) - 0.5));
        }
    }
    rock *= 0.45 + 1.1 * h;
    s.base_color.rgb = clamp(mix(sand, rock * 1.25, rocky), 0.0, 1.0);
    // Sand has single grains of glass and shell that glint. Crusts are slimy, and bare rock is dull
    float glint = step(0.93, noise(p.xz * 510.0 + 3.0)) * detail;
    s.roughness = mix(0.92 - 0.55 * glint - 0.10 * (1.0 - r), clamp(mix(0.42, 0.88, bare) + 0.35 * (0.5 - h), 0.25, 0.95), rocky);
    s.emissive = rock * rock * 0.05 * rocky * (1.0 - bare);
}
