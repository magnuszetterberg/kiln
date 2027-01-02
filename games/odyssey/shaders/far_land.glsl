// The land behind the last real tree, as far as one can see: forest from above, clearings, fields, lakes, and bare rock up in the mountains
uniform float trees = 0.0;     // the height in the mesh above which no trees grow
uniform float towns = 0.0;     // the last look from the moon: how bright the lights of towns are at night, as in earth.glsl
uniform float clouds_ = 0.0;   // as there
uniform float over = 0.0;      // for a copy of the real land above its trees: how much it hides the edge of them
uniform float whole = 0.0;     // and how much it hides the rest
uniform float close_ = 0.0;    // 1 when the light of the moon is as on the real land, in place of that on the whole Earth

// Lights of towns in a grid, seen from far above. p: meters from where the film is, pixel: the size of one. The same in earth.glsl
float lights_of(vec2 p, float size, float share, float pixel) {
    float there = 1.0 - smoothstep(0.03, 0.12, pixel / size);
    if (there <= 0.0) return 0.0;
    vec2 cell = floor(p / size);
    float sum = 0.0;
    for (int i = -1; i <= 1; i++) for (int k = -1; k <= 1; k++) {
        vec2 c = cell + vec2(i, k);
        if (random(c + size) > share) continue;
        vec2 to = p - (c + 0.15 + 0.7 * vec2(random(c + 3.7), random(c + 91.3))) * size;
        float wide = size * (0.014 + 0.040 * pow(random(c + 17.1), 3.0)), seen_ = max(wide, pixel);
        // No town is round: it grows along its roads
        float off = length(to) / seen_ * (0.55 + 1.1 * noise(vec3(to / wide * 0.7, cell.x)));
        sum += exp(-off) * (wide * wide) / (seen_ * seen_);
    }
    return sum * there;
}

// Streets, and dark parks between them. 1 on average, and where a pixel is larger than them
float streets(vec2 p, float pixel) {
    float all = 1.0, size = 5200.0;
    for (int i = 0; i < 4; i++) {
        float line = 1.0 - abs(2.0 * noise(vec3(p / size, 3.0)) - 1.0);
        all *= mix(1.0, 0.12 + 2.9 * pow(line, 7.0), 0.9 * (1.0 - smoothstep(0.10, 0.45, pixel / size)));
        p = p * mat2(0.8, 0.6, -0.6, 0.8) + 977.0;
        size *= 0.31;
    }
    return all;
}

float towns_at(vec2 p, float pixel) {
    const mat2 turn = mat2(0.8, 0.6, -0.6, 0.8);
    float all = 1.6 * lights_of(p, 330e3, 0.55, pixel) + lights_of(p * turn, 90e3, 0.60, pixel) + 0.6 * lights_of(p, 27e3, 0.65, pixel) + 0.8 * lights_of(p, 11e3, 0.50, pixel) + 0.5 * lights_of(p * turn, 3.1e3, 0.30, pixel);
    all *= smoothstep(3.2e3, 9e3, length(p));
    // Single farms, and lamps along the roads
    float farms = 0.7 * lights_of(p * turn, 640.0, 0.16, pixel) * smoothstep(1.7e3, 2.4e3, length(p));
    return all > 0.0005 ? all * streets(p, pixel) + farms : farms;
}

void surface(inout Surface s, Place at) {
    vec3 p = over > 0.0 ? at.position : at.local;  // the copy is a little larger
    // Far away, one sees the land from the side. There, a pixel is much longer than it is wide
    float pixel = sqrt(length(dFdx(p.xz)) * length(dFdy(p.xz)));
    float away = length(p.xz);
    if (over > 0.0) {
        // Where the real forest ends, this one takes over, along a line that nobody can see
        float edge = max(abs(p.x), abs(p.z)) + 420.0 * (clouds(p.xzz / 310.0 + 7.0, 3) - 0.5) + 60.0 * (noise(p.xz / 24.0) - 0.5);
        // In fine grains, because the air in front of the land is not drawn over transparent things
        float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        s.base_color.a = over * max(whole, smoothstep(1020.0, 1260.0, edge)) > grain ? 1.0 : 0.0;
    }
    vec3 q = vec3(p.x, 0.0, p.z);
    float wide = clouds(q / 5200.0 + 3.0, 4), open_ = clouds(q / 430.0 + 11.0, 4), kinds = clouds(q / 190.0 + 5.0, 3), small = clouds(q / 120.0 + 17.0, 3);
    // Single trees, until they are smaller than a pixel: dark spruces, and birches between them
    float near = 1.0 - smoothstep(3.0, 9.0, pixel);
    float birch = smoothstep(0.52, 0.66, kinds), one = 0.5, round_ = 0.0;
    if (near > 0.0) {
        vec2 cell = floor(p.xz / 7.5), in_ = fract(p.xz / 7.5) - 0.5;
        vec2 off = vec2(random(cell), random(cell + 37.0)) - 0.5;
        one = random(cell + 71.0);
        round_ = (1.0 - smoothstep(0.1, 0.6, length(in_ - off * 0.5))) * near;
    }
    float light = mix(0.16 + 0.40 * birch, step(0.84 - 0.45 * birch, one), near);
    vec3 forest = mix(vec3(0.013, 0.026, 0.012), vec3(0.058, 0.092, 0.024), light * 0.75) * mix(0.9, 0.45 + 1.1 * round_, near);
    // From higher up, stands of other ages, and gaps
    float stand = clouds(q / 66.0 + 41.0, 3);
    forest *= 1.0 + 1.5 * (stand - 0.5) * (1.0 - smoothstep(12.0, 60.0, pixel));
    if (towns > 0.0) {
        // Around the real forest, there are as many gaps between the trees as in that
        float gaps = 0.55 * (1.0 - smoothstep(1800.0, 5200.0, away)) * close_;
        vec3 ground = vec3(0.092, 0.118, 0.050) * (0.55 + 0.9 * stand);
        vec2 cell = floor(p.xz / 9.6), in_ = fract(p.xz / 9.6) - 0.5;
        float tree = smoothstep(0.62, 0.40, length(in_ - 0.5 * (vec2(random(cell), random(cell + 37.0)) - 0.5))) * step(random(cell + 5.0), 0.92);
        forest = mix(forest, mix(forest * 0.35, ground, mix(clamp(0.10 + 0.95 * stand, 0.0, 1.0), 1.0 - tree, 1.0 - smoothstep(6.0, 15.0, pixel))), gaps / 0.55);
    }
    // Fields: each has something else on it
    vec2 row = p.xz * mat2(0.94, 0.34, -0.34, 0.94) + 60.0 * (kinds - 0.5), plot = floor(row / vec2(230.0, 130.0));
    float sown = random(plot), lines = 0.5 + 0.5 * sin(row.y * 0.9) * (1.0 - smoothstep(0.8, 2.5, pixel));
    vec3 meadow = mix(vec3(0.068, 0.074, 0.030), vec3(0.046, 0.064, 0.022), kinds);
    vec3 field = mix(mix(vec3(0.052, 0.080, 0.022), vec3(0.110, 0.098, 0.046), step(0.45, sown)), vec3(0.070, 0.052, 0.036), step(0.80, sown)) * (0.92 + 0.16 * lines);
    float farm = smoothstep(0.655, 0.675, open_ + 0.20 * (wide - 0.5)) * smoothstep(2600.0, 3800.0, away);
    float clear_ = max(farm, smoothstep(0.700, 0.715, small + 0.10 * (wide - 0.5)));
    vec3 color = mix(forest, mix(meadow, field, farm), clear_);
    // Roads between the fields and through the woods
    float way_ = abs(noise(vec3(q.xz / 2900.0, 8.0)) + 0.03 * (kinds - 0.5) - 0.5) * 2900.0 / 1.6;
    color = mix(color, vec3(0.120, 0.115, 0.108), 0.75 * (1.0 - smoothstep(4.0, 4.0 + max(3.0, pixel), way_)) * min(1.0, 7.0 / max(pixel, 1.0)) * smoothstep(2200.0, 3200.0, away));
    s.roughness = 0.95;
    // Rock, and the last snow of the spring
    float above = p.y - trees + 220.0 * (kinds - 0.5) + 300.0 * (wide - 0.5), steep = 1.0 - at.normal.y;
    if (trees > 0.0 && above > -60.0) {
        float cracks = clouds(p / vec3(70.0, 30.0, 70.0), 4);
        vec3 rock = mix(vec3(0.060, 0.058, 0.052), vec3(0.150, 0.142, 0.128), cracks);
        rock = mix(rock, vec3(0.50, 0.53, 0.56), smoothstep(280.0, 520.0, above + 500.0 * (cracks - 0.5)) * (1.0 - smoothstep(0.24, 0.40, steep)));
        color = mix(color, rock, smoothstep(-60.0, 60.0, above));
    }
    // Lakes lie where it is flat
    float shore = clouds(q / 2400.0 + 29.0, 4);
    float lake = smoothstep(0.668, 0.674, shore) * (trees > 0.0 ? 1.0 - smoothstep(0.010, 0.035, steep) : 1.0) * smoothstep(1900.0, 2600.0, away);
    color = mix(color, vec3(0.010, 0.026, 0.032), lake);
    s.roughness = mix(s.roughness, 0.12, lake);
    // From high up, and far from the film, it is the real land of a satellite picture. The mountains are not in that
    float real = max(smoothstep(24e3, 41e3, away), smoothstep(25.0, 110.0, pixel));
    vec3 seen_ = over > 0.0 ? image(p.xz / 90e3 + 0.5).rgb : s.base_color.rgb, stored = 255.0 * pow(seen_, vec3(1.0 / 2.2));
    float wet = smoothstep(4.0, 14.0, stored.b - max(stored.r, stored.g)) * (1.0 - smoothstep(110.0, 150.0, stored.g));
    seen_ = mix(seen_ * 1.25, vec3(0.008, 0.026, 0.062), wet);
    real *= 1.0 - smoothstep(-60.0, 60.0, above) * step(1.0, trees) * (1.0 - smoothstep(36e3, 42e3, away));
    color = mix(color, seen_, real);
    s.roughness = mix(s.roughness, 0.95, real);
    s.base_color.rgb = color;
    if (towns > 0.0) {
        // The same night, clouds, and air as in earth.glsl, so that nobody sees where this map ends
        vec3 way = normalize(vec3(p.x, 6371000.0, p.z));
        if (clouds_ > 0.0) {
            vec3 turn = vec3(noise(way * 4.0), noise(way * 4.0 + 9.0), noise(way * 4.0 + 17.0)) - 0.5;
            float fields = clouds(way * 2.6 + turn * 0.5 + 4.0, 3), fine = clouds(way * vec3(9.0) + turn * 3.0, 6);
            float white = smoothstep(0.50, 0.78, fine * 0.62 + fields * 0.62 - 0.12 + 0.12 * (clouds_ - 0.5)) * min(1.0, clouds_ * 2.0);
            color = mix(color, vec3(0.72), white * 0.9) * 0.92 + vec3(0.002, 0.008, 0.022);
        }
        s.emissive = color * mix(vec3(0.030, 0.045, 0.075), vec3(0.075, 0.075, 0.075), close_) + vec3(0.00035, 0.00075, 0.00150) * (1.0 - close_);
        float mountain = smoothstep(-60.0, 60.0, above) * step(1.0, trees);
        s.emissive += vec3(1.0, 0.58, 0.24) * towns * towns_at(p.xz, pixel) * (1.0 - max(lake * (1.0 - real), wet * real)) * (1.0 - mountain);
        // Nothing is mirrored, because the sky is not the same everywhere
        s.base_color.rgb = vec3(0.0);
        s.metallic = 1.0;
        s.roughness = 1.0;
    }
}
