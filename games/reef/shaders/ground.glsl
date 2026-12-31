// The sea floor: sand with ripples in the channels, and rock with a crust of many colors on the reef.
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
    float rocky = smoothstep(0.35, 0.62, steep * 2.1 + clamp((p.y - sand_level - 0.35) * 0.55, 0.0, 1.0) + 0.5 * (lump(p * 1.3) - 0.5));

    vec3 color = vec3(0.0);
    vec3 normal = s.normal;
    float rough = 0.0;
    s.emissive = vec3(0.0);
    if (rocky < 1.0) {
        vec2 slope;
        float r = ripples(p.xz, slope);
        vec3 sand = mix(vec3(0.62, 0.55, 0.42), vec3(0.83, 0.78, 0.66), 0.35 + 0.45 * r + 0.2 * noise(p.xz * 1.1));
        float glint = 0.0;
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
        color = sand * (1.0 - rocky);
        rough = (0.92 - 0.55 * glint - 0.10 * (1.0 - r)) * (1.0 - rocky);
    }
    if (rocky > 0.0) {
        // Patches of algae, sponge, and young coral
        float who = 0.0;
        vec3 unused;
        float patch_ = cells(p * 4.2 + 1.3 * lump(p * 5.0) + 0.45 * noise(p * 23.0), who, unused);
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
        if (detail > 0.01 && rocky > 0.5) {
            vec3 change;
            h = rock_height(p, wide, change);
            change -= dot(change, normal) * normal;
            normal = normalize(normal - change * 2.6 * detail);
        }
        rock *= 0.45 + 1.1 * h;
        color += rock * 1.25 * rocky;
        // Crusts are slimy, and bare rock is dull
        rough += clamp(mix(0.42, 0.88, bare) + 0.35 * (0.5 - h), 0.25, 0.95) * rocky;
        s.emissive = rock * rock * 0.05 * rocky * (1.0 - bare);
    }
    s.base_color.rgb = clamp(color, 0.0, 1.0);
    s.normal = normal;
    s.roughness = rough;
}
