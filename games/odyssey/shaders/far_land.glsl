// The land behind the last real tree, as far as one can see: forest from above, clearings, lakes, and bare rock up in the mountains
uniform float trees = 0.0;     // the height in the mesh above which no trees grow
uniform float towns = 0.0;     // how bright the lights of villages are at night, as in earth.glsl

// Lights of towns in a grid, seen from far above. p: meters from where the film is, pixel: the size of one
float lights_of(vec2 p, float size, float share, float pixel) {
    vec2 cell = floor(p / size);
    float sum = 0.0;
    for (int i = -1; i <= 1; i++) for (int k = -1; k <= 1; k++) {
        vec2 c = cell + vec2(i, k);
        if (random(c + size) > share) continue;
        vec2 to = p - (c + 0.15 + 0.7 * vec2(random(c + 3.7), random(c + 91.3))) * size;
        float wide = size * (0.018 + 0.055 * pow(random(c + 17.1), 3.0)), seen_ = max(wide, pixel);
        sum += exp(-length(to) / seen_ * (1.0 + 0.8 * noise(vec3(to / wide * 0.9, cell.x)))) * (wide * wide) / (seen_ * seen_);
    }
    return sum;
}

void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    float pixel = length(fwidth(p));
    vec3 q = vec3(p.x, 0.0, p.z);
    float wide = clouds(q / 5200.0 + 3.0, 4), open_ = clouds(q / 430.0 + 11.0, 4), kinds = clouds(q / 190.0 + 5.0, 3);
    // Single trees, until they are smaller than a pixel: dark spruces, and birches between them
    float near = 1.0 - smoothstep(3.0, 14.0, pixel);
    float birch = smoothstep(0.50, 0.62, kinds), one = 0.5, round_ = 0.0;
    if (near > 0.0) {
        vec2 cell = floor(p.xz / 7.5), in_ = fract(p.xz / 7.5) - 0.5;
        vec2 off = vec2(random(cell), random(cell + 37.0)) - 0.5;
        one = random(cell + 71.0);
        round_ = (1.0 - smoothstep(0.1, 0.6, length(in_ - off * 0.5))) * near;
    }
    float light = mix(0.25 + 0.45 * birch, step(0.80 - 0.45 * birch, one), near);
    vec3 forest = mix(vec3(0.014, 0.031, 0.012), vec3(0.070, 0.120, 0.022), light * 0.75) * mix(0.9, 0.45 + 1.1 * round_, near);
    vec3 meadow = mix(vec3(0.095, 0.086, 0.036), vec3(0.058, 0.074, 0.025), kinds);
    float clear_ = smoothstep(0.640, 0.665, open_ + 0.16 * (wide - 0.5) + 0.13 * (kinds - 0.5) + 0.05 * (noise(p.xz / 23.0) - 0.5));
    vec3 color = mix(forest, meadow, clear_);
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
    float lake = smoothstep(0.668, 0.674, shore) * (trees > 0.0 ? 1.0 - smoothstep(0.010, 0.035, steep) : 1.0);
    color = mix(color, vec3(0.010, 0.026, 0.032), lake);
    s.roughness = mix(s.roughness, 0.12, lake);
    // From high up, and far from the film, it is the real land of a satellite picture. The mountains are not in that
    float real = max(smoothstep(24e3, 41e3, length(p.xz)), smoothstep(25.0, 110.0, pixel));
    vec3 seen_ = s.base_color.rgb * 1.25;
    real *= 1.0 - smoothstep(-60.0, 60.0, above) * step(1.0, trees) * (1.0 - smoothstep(36e3, 42e3, length(p.xz)));
    color = mix(color, seen_, real);
    s.roughness = mix(s.roughness, 0.95, real);
    s.base_color.rgb = color;
    if (towns > 0.0) {
        float all = lights_of(p.xz, 11e3, 0.55, pixel) + 0.6 * lights_of(p.xz * mat2(0.8, 0.6, -0.6, 0.8), 3.1e3, 0.35, pixel);
        s.emissive += vec3(1.0, 0.58, 0.24) * towns * all * (1.0 - lake) * smoothstep(3e3, 7e3, length(p.xz)) * (1.0 - smoothstep(-60.0, 60.0, above) * step(1.0, trees));
    }
}
