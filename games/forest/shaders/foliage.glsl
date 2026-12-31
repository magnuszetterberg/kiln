// Cuts branches, ferns, and small leaves out of flat sheets. u goes from the stem to the tip, and v from side to side.
uniform float kind = 0.0;   // 0 spruce, 1 fern, 2 birch, 3 blueberry
uniform float wind = 0.0;

float line(float x, float half_, float soft) { return 1.0 - smoothstep(half_ - soft, half_ + soft, abs(x)); }

void surface(inout Surface s, Place at) {
    vec2 uv = at.uv;
    float side = uv.y * 2.0 - 1.0, away = abs(side);
    vec2 pixel = fwidth(uv);
    float shape = 0.0, light = 0.5;
    vec3 dark, bright;
    float own = noise(at.position * 0.7), some = noise(at.position * 3.1 + 5.0);
    if (kind < 0.5) {
        // Twigs that leave the stem at an angle, with needles on both sides
        // Small sprays, which are parts of a branch that is close, have fewer of them
        bool small = uv.x > 1.5;
        if (small) uv.x -= 2.0;
        float many = small ? 24.0 : 62.0;
        float t = uv.x * (small ? 7.0 : 15.0) - away * (small ? 1.8 : 3.6) + (side > 0.0 ? 0.5 : 0.0);
        float twig = fract(t) - 0.5, which = floor(t);
        float long_ = 0.80 + 0.35 * random(vec2(which, side > 0.0 ? 1.0 : 2.0));
        // Needles point outward along each twig, and end at different lengths
        float needles = fract(away * many - abs(twig) * 7.0) - 0.5;
        float far = smoothstep(0.004, 0.014, max(pixel.x, pixel.y * 0.5));
        float reach = 0.40 - 0.20 * smoothstep(long_ - 0.35, long_, away) - 0.10 * (1.0 - far) * random(vec2(floor(away * many - abs(twig) * 7.0), which));
        float body = 1.0 - smoothstep(reach - 0.04, reach + 0.04, abs(twig));
        float comb = mix(1.0 - smoothstep(0.20, 0.34, abs(needles)), 1.0, far);
        shape = max(body * comb, line(twig, 0.05, 0.02) * step(away, long_));
        shape = max(shape * step(away, long_), line(side, 0.04, 0.015));
        dark = vec3(0.008, 0.017, 0.008);
        bright = vec3(0.038, 0.066, 0.024);
        light = 0.25 + 0.6 * uv.x * uv.x + 0.5 * away * away - 0.35 * abs(twig);
        if (line(twig, 0.05, 0.02) > 0.5 && far < 0.5) { dark = vec3(0.03, 0.02, 0.012); bright = dark * 1.6; }
    } else if (kind < 1.5) {
        // Each side leaf of a fern is itself cut into small ones
        float t = uv.x * 21.0 - away * 1.2;
        float leaf = fract(t) - 0.5;
        float half_ = 0.46 * (1.0 - 0.72 * away);
        float teeth = 0.09 * abs(fract(away * 13.0) * 2.0 - 1.0);
        float far = smoothstep(0.020, 0.050, pixel.x);
        shape = mix(1.0 - smoothstep(half_ - teeth - 0.03, half_ - teeth + 0.03, abs(leaf)), 1.0 - smoothstep(0.45, 0.60, away), far) * smoothstep(0.05, 0.10, uv.x);
        shape = max(shape, line(side, 0.045, 0.015));
        dark = vec3(0.020, 0.042, 0.008);
        bright = vec3(0.105, 0.170, 0.030);
        light = 0.35 + 0.4 * uv.x + 0.5 * (0.5 - abs(leaf)) - 0.3 * line(leaf, 0.04, 0.02);
        // Some fronds turn brown in autumn
        float old = 0.85 * smoothstep(0.64, 0.80, noise(at.position * 1.3 + 31.0) + 0.14 * uv.x);
        dark = mix(dark, vec3(0.045, 0.024, 0.008), old);
        bright = mix(bright, vec3(0.170, 0.105, 0.035), old);
    } else {
        bool birch = kind < 2.5;
        vec2 grid = birch ? uv * vec2(7.0, 6.0) : uv * vec2(5.0, 3.0);
        vec2 cell = floor(grid);
        for (int i = 0; i < 4; ++i) {
            vec2 c = cell + vec2(i & 1, i >> 1) - step(fract(grid), vec2(0.5));
            float r = random(c + 3.7), turn = (r - 0.5) * 4.0 + (c.y > 2.0 ? 0.7 : -0.7);
            vec2 q = grid - c - 0.5 - 0.3 * vec2(random(c + 9.1) - 0.5, random(c + 1.3) - 0.5);
            q = vec2(cos(turn) * q.x + sin(turn) * q.y, cos(turn) * q.y - sin(turn) * q.x);
            float half_ = birch ? 0.34 * (1.0 - smoothstep(-0.30, 0.52, q.x)) * smoothstep(-0.48, -0.28, q.x) : 0.27 * sqrt(max(0.0, 1.0 - q.x * q.x * 5.5));
            float here = half_ - abs(q.y);
            if (here > 0.0 && random(c + 5.0) > (birch ? 0.18 : 0.12)) {
                shape = 1.0;
                light = 0.35 + 0.6 * r - 0.4 * line(q.y, 0.02, 0.015);
            }
        }
        shape = max(shape, line(side + 0.15 * sin(uv.x * 7.0), 0.03, 0.01) * step(uv.x, 0.8));
        dark = birch ? vec3(0.050, 0.050, 0.006) : vec3(0.014, 0.034, 0.010);
        bright = birch ? vec3(0.330, 0.200, 0.022) : vec3(0.070, 0.120, 0.030);
        if (birch) bright = mix(bright, vec3(0.170, 0.190, 0.030), smoothstep(0.35, 0.65, own));
        if (!birch) bright = mix(bright, vec3(0.200, 0.050, 0.020), smoothstep(0.62, 0.75, some));
    }
    s.base_color = vec4(mix(dark, bright, clamp(light, 0.0, 1.0)) * (0.65 + 0.7 * own) * (0.8 + 0.4 * some), shape);
    s.roughness = 0.62;
}
