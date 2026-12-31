// The sea floor: sand with ripples in the channels, and old, dead coral on the reef, with short algae, pink crusts, and bare spots.
uniform float sand_level = -9.7;

float lump(vec3 p) { return 0.6 * noise(p) + 0.4 * noise(p * 2.3 + 5.0); }

// Slopes say how much something rises in each direction, so that bumps only need one look at it.
float cells(vec3 p, out float who, out vec3 slope) {
    vec3 cell = floor(p - 0.5), found = vec3(0.0);
    float best = 9.0;
    for (int i = 0; i < 8; ++i) {
        vec3 c = cell + vec3(i & 1, (i >> 1) & 1, i >> 2);
        vec3 gap = p - (c + 0.25 + 0.5 * random3(c));
        float d = dot(gap, gap);
        if (d < best) { best = d; slope = gap; found = c; }
    }
    who = random(found + 11.0);
    best = sqrt(best);
    slope /= max(best, 1e-4);
    return best;
}

float ripples(vec2 p, out vec2 slope) {
    vec3 a1, a2, a3, a4;
    vec2 q = p + 0.35 * vec2(noise(vec3(p * 0.9, 0.5), a1), noise(vec3(p * 0.9 + 40.0, 0.5), a2)) + 1.2 * noise(vec3(p * 0.21, 0.5), a3);
    float angle = q.x * 21.0 + 2.5 * sin(q.y * 1.1) + 3.0 * noise(vec3(q * 0.8, 0.5), a4);
    float a = sin(angle);
    vec2 g = vec2(21.0, 2.75 * cos(q.y * 1.1)) + 2.4 * a4.xy;
    g += 0.315 * (g.x * a1.xy + g.y * a2.xy) + 0.252 * (g.x + g.y) * a3.xy;
    slope = 0.5 * (1.0 - 0.6 * a) * cos(angle) * g;
    return 0.5 + 0.5 * a * (1.0 - 0.3 * a);
}

// Change is how much the rock rises over 8 mm in each direction. Wide is the size of a pixel in meters.
float rock_height(vec3 p, float wide, out vec3 change) {
    const float e = 0.008;
    vec3 s1, s2, s3, s4, s5, s6;
    // Old limestone: lumps, holes that something once lived in, and turf of short algae
    float lumps = 0.6 * noise(p * 5.0, s1) + 0.4 * noise(p * 11.5 + 5.0, s2);
    change = 0.50 * e * (3.0 * s1 + 4.6 * s2);
    float who;
    float t = clamp((cells(p * 9.0 + 0.8 * noise(p * 14.0, s2), who, s1) - 0.16) / 0.26, 0.0, 1.0);
    float holes = t * t * (3.0 - 2.0 * t);
    change += 0.22 * e * 6.0 * t * (1.0 - t) / 0.26 * (9.0 * s1 + 11.2 * (s1.x + s1.y + s1.z) * s2);
    float rough = noise(p * 38.0 + 2.0 * noise(p * 11.0, s4), s3);
    change += 0.20 * e * (38.0 * s3 + 22.0 * (s3.x + s3.y + s3.z) * s4);
    // The turf is finer than 8 mm, so its slope would be too steep. Nor can it be seen from far away.
    float turf = 0.5, near_ = 1.0 - smoothstep(0.004, 0.012, wide);
    if (near_ > 0.0) {
        turf = mix(0.5, 0.6 * noise(p * vec3(150.0, 60.0, 150.0), s5) + 0.4 * noise(p * 330.0, s6), near_);
        change += 0.16 * near_ * (0.6 * vec3(0.55, 0.45, 0.55) * s5 + 0.4 * 0.55 * s6);
    }
    return 0.50 * lumps + 0.22 * holes + 0.20 * rough + 0.16 * turf;
}

void surface(inout Surface s, Place at) {
    vec3 p = at.position;
    float wide = length(fwidth(p));
    float detail = 1.0 - smoothstep(0.006, 0.05, wide);
    float steep = 1.0 - at.normal.y;
    // The layer of rock in the deep part has no blue in its color, which is not used for anything else
    float is_rock = 1.0 - s.base_color.b;
    float rocky = smoothstep(0.35, 0.62, 1.1 * is_rock + steep * 2.1 + clamp((p.y - sand_level - 0.35) * 0.55, 0.0, 1.0) + 0.5 * (lump(p * 1.3) - 0.5));

    vec3 color = vec3(0.0);
    vec3 normal = s.normal;
    float rough = 0.0;
    s.emissive = vec3(0.0);
    if (rocky < 1.0) {
        vec2 slope;
        float r = ripples(p.xz, slope);
        vec3 sand = mix(vec3(0.62, 0.55, 0.42), vec3(0.83, 0.78, 0.66), 0.35 + 0.45 * r + 0.2 * noise(p.xz * 1.1));
        float glint = 0.0;
        // Tracks, burrows, and what fish dig up: sand is never smooth for long
        vec3 dug;
        float holes = noise(vec3(p.xz * 6.5, 2.0), dug);
        slope += 14.0 * dug.xy * smoothstep(0.3, 0.7, noise(p.xz * 0.8 + 11.0));
        sand *= 0.88 + 0.24 * holes;
        if (detail > 0.0) {
            sand *= 0.9 + 0.25 * (noise(p.xz * 420.0) * detail - 0.5);
            sand = mix(sand, vec3(0.75, 0.45, 0.42), 0.35 * smoothstep(0.86, 0.95, noise(p.xz * 60.0)) * detail);  // bits of shell
            // Single grains of glass and shell glint
            glint = step(0.93, noise(p.xz * 510.0 + 3.0)) * detail;
        } else {
            sand *= 0.775;
        }
        if (detail > 0.01 && rocky <= 0.5) {
            normal = normalize(normal - vec3(slope.x, 0, slope.y) * 0.012 * detail - 0.12 * detail * vec3(noise(p.xz * 380.0) - 0.5, 0, noise(p.xz * 380.0 + 9.0) - 0.5));
        }
        // Sand is clean only where waves move it. Else a brown film of small algae grows on it, and grit gathers near the reef.
        float film = smoothstep(0.42, 0.78, 0.6 * noise(p.xz * 0.55 + 3.0) + 0.4 * noise(p.xz * 2.7));
        float near_reef = clamp((p.y - sand_level) * 1.6 + 0.35, 0.0, 1.0);
        sand *= mix(vec3(1.0), vec3(0.66, 0.60, 0.46), 0.75 * film);
        float grit = smoothstep(0.60, 0.70, noise(p.xz * 34.0) + 0.16 * near_reef) * detail;
        sand = mix(sand, mix(vec3(0.30, 0.25, 0.18), vec3(0.78, 0.72, 0.62), noise(p.xz * 21.0 + 7.0)), 0.55 * grit * near_reef);
        color = 0.85 * sand * (1.0 - rocky);
        rough = (0.92 - 0.55 * glint - 0.10 * (1.0 - r)) * (1.0 - rocky);
    }
    if (rocky > 0.0) {
        // Patches of algae, sponge, and young coral
        float who = 0.0;
        vec3 unused;
        float patch_ = cells(p * 4.2 + 1.3 * lump(p * 5.0) + 0.45 * noise(p * 23.0), who, unused);
        // Most of it is under a felt of short algae that holds sand. Pink crusts of coralline algae like steep and shaded places.
        // What is smaller than a pixel only costs time
        float grain = 0.5, grainy = 1.0 - smoothstep(0.008, 0.020, wide);
        if (grainy > 0.0) grain = mix(0.5, 0.6 * noise(p * 47.0) + 0.4 * noise(p * 118.0), grainy);
        float relief = 1.0 - smoothstep(0.006, 0.024, wide);
        float felt = clamp(0.35 * noise(p * 2.1) + 0.35 * noise(p * 7.3 + 4.0) + 0.9 * (grain - 0.35), 0.0, 1.0);
        vec3 rock = mix(vec3(0.115, 0.095, 0.050), vec3(0.235, 0.205, 0.140), felt);
        rock = mix(rock, vec3(0.120, 0.130, 0.050), 0.6 * smoothstep(0.62, 0.80, noise(p * 3.4 + 20.0)));
        float inside = 1.0 - smoothstep(0.42, 0.52, patch_ + 0.30 * (noise(p * 9.0) - 0.5) + 0.35 * (grain - 0.5));
        float pink = inside * step(who, 0.24 + 0.30 * clamp(steep, 0.0, 1.0));
        rock = mix(rock, mix(vec3(0.300, 0.170, 0.175), vec3(0.250, 0.150, 0.190), fract(who * 17.0)), 0.75 * pink);
        rock = mix(rock, vec3(0.440, 0.400, 0.310), 0.7 * inside * step(0.88, who));  // where a fish has scraped, or coral died lately
        // Sand settles on what is flat
        rock = mix(rock, vec3(0.500, 0.450, 0.350), 0.55 * smoothstep(0.80, 0.97, at.normal.y) * smoothstep(0.56, 0.70, 0.7 * noise(p * 4.7 + 8.0) + 0.45 * grain));
        float bare = 1.0 - pink;
        float h = 0.5;
        if (relief > 0.01 && rocky > 0.5) {
            vec3 change;
            h = mix(0.5, rock_height(p, wide, change), relief);
            change -= dot(change, normal) * normal;
            normal = normalize(normal - change * 4.2 * relief);
        }
        rock *= 0.15 + 1.7 * h;
        // Threads of algae and grains of sand, for a diver who is less than a meter away
        float close = 1.0 - smoothstep(0.0012, 0.0040, wide);
        if (close > 0.0) {
            vec3 fine1, fine2;
            float threads = 0.55 * noise(p * vec3(310.0, 120.0, 310.0), fine1) + 0.45 * noise(p * 640.0, fine2);
            rock *= 1.0 + 1.3 * close * (threads - 0.5);
            vec3 change = 0.5 * fine1 + 0.4 * fine2;
            change -= dot(change, normal) * normal;
            normal = normalize(normal - 0.30 * close * change);
        }
        color += rock * 1.25 * rocky;
        // Crusts are slimy, and bare rock is dull
        rough += clamp(mix(0.42, 0.88, bare) + 0.35 * (0.5 - h), 0.25, 0.95) * rocky;
        }
    s.base_color.rgb = clamp(color, 0.0, 1.0);
    s.normal = normal;
    s.roughness = rough;
}
