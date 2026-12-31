// Written by tools/make_scene.py from tools/shaders/shoal.part and paint.part.
// A shoal. Each fish is a copy with a place of its own, and this moves them all along a closed way, without any script.
// Where a copy is, from the middle of the shoal: X is how far beside the way it swims, Y above it, and Z behind the first.
uniform float species = 7.0;
uniform float middle_x = 0.0;
uniform float middle_y = 0.0;
uniform float middle_z = 0.0;
uniform float wide_x = 5.0;   // of the way, in meters
uniform float wide_z = 5.0;
uniform float hills = 0.4;    // how far it goes up and down
uniform float speed = 0.5;    // meters per second, backward if below 0
uniform float chaos = 0.0;    // 0 for a stream, 1 for a cloud, in which each has a way of its own
uniform float phase = 0.0;
uniform float dart = 0.12;    // meters that each strays from its way
uniform float wag = 9.0;

// The colors of fish. Species are numbers, see SPECIES in tools/make_scene.py. In the mesh, a fish is 1 m long, its nose is at
// Z -0.5, and Y is up. The whole part of V is 0 for the body, 1 for fins, 2 for the tail, 3 for the side fins, and 4 for eyes.
float bar(float x, float middle, float half_width, float soft) { return 1.0 - smoothstep(half_width - soft, half_width + soft * 1.6, abs(x - middle)); }
float stripes(float x, float count) { return 0.5 + 0.5 * sin(x * 6.28318 * count); }
float spots(vec2 p, float radius) {
    vec2 q = vec2(p.x + 0.5 * mod(floor(p.y), 2.0), p.y);
    vec2 cell = floor(q);
    vec2 gap = fract(q) - 0.5 - 0.42 * (vec2(random(cell), random(cell + 9.0)) - 0.5);
    float r = radius * (0.65 + 0.6 * random(cell + 21.0));
    gap *= 1.0 + 0.35 * (vec2(random(cell + 3.0), random(cell + 6.0)) - 0.5);
    return 1.0 - smoothstep(r - 0.08, r + 0.10, length(gap));
}

void paint(inout Surface f, Place at, float kind_of_fish, float whose) {
    float part = floor(at.uv.y);
    float s = at.local.z + 0.5;
    float h = at.local.y;
    float u = at.uv.x;
    float edge = part > 0.5 && part < 3.5 ? smoothstep(0.75, 0.95, u) : 0.0;
    float fin = part > 0.5 && part < 3.5 ? 1.0 : 0.0;
    vec3 c = vec3(0.7);
    float shine = 0.35;
    // Marks wander, get wider and thinner, and are different on each fish and on both of its sides
    vec3 who = vec3(whose * 37.0, whose * 91.0, sign(at.local.x) * 3.7 * step(part, 0.5));
    vec3 q3 = vec3(s, h, 0.0);
    float wide_wander = noise(q3 * 6.0 + who) - 0.5, small_wander = noise(q3 * 21.0 + who) - 0.5, tiny = noise(q3 * 75.0 + who) - 0.5;
    float true_s = s, true_h = h;
    if (part < 3.5) {
        s += 0.045 * wide_wander + 0.016 * small_wander + 0.007 * tiny;
        h += 0.030 * (noise(q3 * 6.0 + who + 40.0) - 0.5) + 0.013 * (noise(q3 * 21.0 + who + 40.0) - 0.5) + 0.006 * tiny;
    }
    int k = int(kind_of_fish + 0.5);
    if (k == 0) {  // clownfish
        c = mix(vec3(1.0, 0.24, 0.01), vec3(1.0, 0.36, 0.03), smoothstep(-0.12, 0.12, -h));
        float curve_ = 0.9 * h * h;
        float white = max(max(bar(s, 0.235 + curve_, 0.034, 0.006), bar(s, 0.50 + 0.05 * cos(h * 14.0), 0.045, 0.006)), bar(s, 0.79, 0.024, 0.006));
        float black = max(max(bar(s, 0.235 + curve_, 0.049, 0.006), bar(s, 0.50 + 0.05 * cos(h * 14.0), 0.060, 0.006)), bar(s, 0.79, 0.038, 0.006));
        c = mix(mix(c, vec3(0.01), black), vec3(0.95, 0.97, 1.0), white);
        c = mix(c, vec3(0.01), edge * 0.95);
    } else if (k == 1) {  // blue tang
        c = vec3(0.01, 0.10, 0.85);
        float ring = bar(length((vec2(s, h) - vec2(0.50, 0.03)) * vec2(1.0, 1.9)), 0.235, 0.045, 0.012) * step(-0.045, h);
        float eye_line = bar(h, 0.085 + 0.12 * (s - 0.2), 0.028, 0.012) * smoothstep(0.12, 0.17, s) * (1.0 - smoothstep(0.62, 0.7, s));
        float back = smoothstep(0.62, 0.68, s) * bar(h, 0.0, 0.06, 0.02);
        c = mix(c, vec3(0.005, 0.005, 0.03), max(max(ring, eye_line), back) * (1.0 - fin));
        if (part == 1.0) c = mix(c, vec3(0.005, 0.005, 0.03), edge);
        if (part == 2.0 || s > 0.80 && abs(h) < 0.05) c = mix(vec3(1.0, 0.78, 0.0), vec3(0.01), part == 2.0 ? smoothstep(0.10, 0.13, abs(h)) : 0.0);
        if (part == 3.0) c = mix(c, vec3(1.0, 0.75, 0.0), smoothstep(0.55, 0.8, u));
    } else if (k == 2) {  // yellow tang
        c = mix(vec3(1.0, 0.72, 0.0), vec3(1.0, 0.86, 0.10), stripes(s * 1.0 + h * 0.2, 9.0) * fin);
        c = mix(c, vec3(1.0), bar(s, 0.80, 0.025, 0.01) * bar(h, 0.0, 0.012, 0.005));
    } else if (k == 3) {  // Moorish idol
        c = mix(vec3(0.95, 0.93, 0.80), vec3(1.0, 0.80, 0.10), smoothstep(0.42, 0.62, s));
        float black = max(bar(s + 0.12 * h, 0.27, 0.075, 0.008), bar(s - 0.10 * h, 0.67, 0.075, 0.008));
        c = mix(c, vec3(0.008), black);
        if (part == 2.0) c = mix(vec3(0.01), vec3(0.95), edge);
        if (s < 0.12) c = mix(vec3(0.02), vec3(1.0, 0.35, 0.02), bar(h, 0.012, 0.012, 0.006) * step(0.04, s));
        if (u > 0.2 && part == 1.0 && h > 0.42) c = vec3(0.95);
    } else if (k == 4) {  // emperor angelfish
        float slant = h * 0.95 + s * 0.32;
        float line = smoothstep(0.45, 0.62, stripes(slant, 21.0));
        c = mix(vec3(0.02, 0.09, 0.62), vec3(1.0, 0.74, 0.04), line);
        c = mix(c, vec3(0.35, 0.62, 0.95), 1.0 - smoothstep(0.17, 0.22, s + 0.15 * h));
        c = mix(c, vec3(0.005, 0.01, 0.06), max(bar(s - 0.25 * h, 0.165, 0.030, 0.006), bar(s + 0.55 * h * h * 6.0, 0.335, 0.045, 0.01) * step(-0.14, h)));
        if (part == 2.0) c = vec3(1.0, 0.70, 0.02);
        if (part == 1.0) c = mix(c, vec3(0.03, 0.14, 0.75), smoothstep(0.3, 0.6, u) * 0.8);
    } else if (k == 5) {  // threadfin butterflyfish
        float first = smoothstep(0.35, 0.6, stripes((s - h) * 0.8, 15.0)), second = smoothstep(0.35, 0.6, stripes((s + h) * 0.8, 15.0));
        c = mix(vec3(0.95), vec3(0.28, 0.26, 0.30), (s - 0.55 * h < 0.42 ? first : second) * 0.85);
        c = mix(c, vec3(1.0, 0.72, 0.0), smoothstep(0.55, 0.72, s + 0.35 * max(-h, 0.0)));
        c = mix(c, vec3(0.01), bar(s + 0.15 * h, 0.195, 0.030, 0.006));
        if (part == 1.0) c = mix(vec3(1.0, 0.74, 0.0), vec3(0.01), max(edge * 0.8, bar(s, 0.86, 0.03, 0.01) * step(0.12, h)));
        if (part == 2.0) c = mix(vec3(1.0, 0.76, 0.02), vec3(0.95), edge);
    } else if (k == 6) {  // parrotfish
        vec2 scale_ = vec2(s * 24.0, h * 30.0);
        float net = spots(scale_, 0.40);
        c = mix(vec3(0.90, 0.22, 0.42), vec3(0.00, 0.58, 0.52), net);
        c = mix(c, vec3(0.05, 0.45, 0.95), smoothstep(0.02, 0.12, h) * 0.55);
        c = mix(c, vec3(0.10, 0.75, 0.35), smoothstep(0.55, 0.9, s) * 0.5);
        float face = 1.0 - smoothstep(0.20, 0.27, s);
        c = mix(c, mix(vec3(0.0, 0.60, 0.65), vec3(1.0, 0.32, 0.45), smoothstep(0.55, 0.75, stripes(h * 1.1 + s * 0.35 * sign(h), 13.0))), face);
        if (fin > 0.5) c = mix(vec3(0.95, 0.25, 0.50), vec3(0.0, 0.50, 0.95), max(edge, 1.0 - smoothstep(0.1, 0.25, u)));
        if (s < 0.035) c = vec3(0.75, 0.95, 0.85);
    } else if (k == 7) {  // anthias
        c = mix(vec3(1.0, 0.30, 0.10), vec3(1.0, 0.45, 0.32), smoothstep(-0.1, 0.1, -h));
        c = mix(c, vec3(0.95, 0.22, 0.42), whose > 0.8 ? 0.85 : 0.10);  // males
        c = mix(c, vec3(0.75, 0.25, 0.95), bar(h, 0.015 - 0.20 * (s - 0.15), 0.010, 0.004) * smoothstep(0.12, 0.16, s) * (1.0 - smoothstep(0.30, 0.36, s)));
        if (fin > 0.5) c = mix(vec3(1.0, 0.42, 0.12), vec3(0.85, 0.35, 0.95), edge * 0.7);
    } else if (k == 8) {  // green chromis
        c = mix(vec3(0.10, 0.85, 0.70), vec3(0.30, 0.95, 0.85), stripes(h, 26.0) * 0.6);
        c = mix(c, vec3(0.05, 0.45, 0.95), smoothstep(0.0, 0.12, h) * 0.6);
        shine = 0.22;
    } else if (k == 9) {  // sergeant major
        c = mix(vec3(0.80, 0.90, 0.95), vec3(1.0, 0.85, 0.05), smoothstep(-0.02, 0.10, h));
        float bars = 0.0;
        for (int i = 0; i < 5; ++i) bars = max(bars, bar(s, 0.24 + 0.125 * float(i), 0.030, 0.008));
        c = mix(c, vec3(0.01, 0.015, 0.04), bars * (1.0 - smoothstep(0.08, 0.14, -h)));
        if (part == 2.0) c = vec3(0.45, 0.52, 0.55);
    } else if (k == 10) {  // clown triggerfish
        c = vec3(0.008, 0.010, 0.020);
        c = mix(c, vec3(0.95), spots(vec2(s * 7.5, h * 7.5 + 0.2), 0.30) * smoothstep(0.02, 0.05, -h) * (1.0 - fin));
        float net = 1.0 - spots(vec2(s * 22.0, h * 22.0), 0.30);
        c = mix(c, vec3(1.0, 0.80, 0.10), net * smoothstep(0.075, 0.11, h) * bar(s, 0.50, 0.16, 0.03));
        c = mix(c, vec3(1.0, 0.42, 0.02), 1.0 - smoothstep(0.055, 0.075, s));
        c = mix(c, vec3(1.0, 0.85, 0.15), bar(s - 0.2 * h, 0.115, 0.010, 0.004));
        if (fin > 0.5) c = part == 2.0 ? mix(vec3(1.0, 0.75, 0.05), vec3(0.01), edge) : vec3(0.90, 0.95, 0.80);
    } else if (k == 11) {  // royal gramma
        float mix_ = smoothstep(0.44, 0.60, s + 0.05 * (random(floor(vec2(s, h) * 60.0)) - 0.5));
        c = mix(vec3(0.55, 0.02, 0.85), vec3(1.0, 0.72, 0.02), mix_);
        shine = 0.3;
    } else if (k == 12) {  // fusilier
        c = mix(vec3(0.55, 0.85, 1.0), vec3(0.02, 0.35, 0.95), smoothstep(-0.05, 0.03, h));
        c = mix(c, vec3(1.0, 0.82, 0.05), bar(h, 0.050 - 0.03 * s, 0.017, 0.006) + (part == 2.0 && h > 0.0 ? 1.0 : 0.0));
        shine = 0.18;
    } else if (k == 13) {  // bluestripe snapper
        c = mix(vec3(1.0, 0.75, 0.02), vec3(1.0, 0.90, 0.55), smoothstep(0.05, 0.12, -h));
        float line = 0.0;
        for (int i = 0; i < 4; ++i) line = max(line, bar(h, 0.075 - 0.038 * float(i), 0.0075, 0.003));
        c = mix(c, vec3(0.15, 0.55, 1.0), line * (1.0 - fin) * smoothstep(0.06, 0.10, s));
    } else if (k == 14) {  // wrasse
        float bars = smoothstep(0.35, 0.65, stripes(s + 0.6 * abs(h), 11.0));
        c = mix(vec3(0.02, 0.62, 0.35), vec3(0.95, 0.20, 0.35), bars);
        c = mix(c, vec3(0.05, 0.35, 0.95), 1.0 - smoothstep(0.16, 0.24, s));
        c = mix(c, vec3(0.1, 0.95, 0.75), bar(h, 0.02, 0.008, 0.004));
        if (fin > 0.5) c = mix(vec3(1.0, 0.40, 0.05), vec3(0.05, 0.6, 1.0), smoothstep(0.4, 0.7, u));
    } else if (k == 15) {  // flame angelfish
        c = mix(vec3(1.0, 0.10, 0.01), vec3(1.0, 0.38, 0.02), bar(s, 0.48, 0.20, 0.08));
        float bars = 0.0;
        for (int i = 0; i < 4; ++i) bars = max(bars, bar(s, 0.36 + 0.105 * float(i), 0.014, 0.005) * (1.0 - smoothstep(0.12, 0.16, abs(h))));
        c = mix(c, vec3(0.01), bars);
        if (part == 1.0) c = mix(c, mix(vec3(0.05, 0.10, 1.0), vec3(0.01), stripes(s, 22.0)), smoothstep(0.5, 0.7, u) * smoothstep(0.6, 0.75, s));
    } else if (k == 16) {  // coral hind
        c = mix(vec3(0.85, 0.06, 0.02), vec3(1.0, 0.25, 0.05), noise(at.local * 14.0));
        vec2 q = vec2(s * 21.0, h * 21.0);
        c = mix(mix(c, vec3(0.25, 0.01, 0.02), spots(q, 0.27)), vec3(0.20, 0.65, 1.0), spots(q, 0.19));
    } else if (k == 17) {  // lionfish
        float bars = smoothstep(0.42, 0.58, stripes(s + 0.05 * noise(at.local * 20.0), 13.0));
        c = mix(vec3(0.95, 0.85, 0.75), vec3(0.45, 0.04, 0.02), bars);
        if (fin > 0.5) c = mix(vec3(0.95, 0.80, 0.68), vec3(0.50, 0.05, 0.02), smoothstep(0.4, 0.6, stripes(u, 6.0)));
        shine = 0.5;
    } else if (k == 18) {  // sprat
        c = mix(vec3(0.85, 0.92, 0.95), vec3(0.10, 0.35, 0.50), smoothstep(0.015, 0.05, h));
        shine = 0.14;
        f.metallic = 0.75;
    } else {  // powder blue tang
        c = vec3(0.18, 0.52, 0.95);
        c = mix(c, vec3(0.01), 1.0 - smoothstep(0.20, 0.225, s + 0.10 * abs(h)));
        c = mix(c, vec3(0.95), bar(s - 0.6 * h, 0.21, 0.05, 0.01) * step(h, -0.05));
        if (part == 1.0) c = h > 0.0 ? vec3(1.0, 0.80, 0.02) : vec3(0.95);
        if (part == 2.0) c = mix(vec3(0.95), vec3(0.01), max(edge, bar(u, 0.45, 0.10, 0.03)));
        if (s > 0.78 && part == 0.0) c = vec3(1.0, 0.80, 0.02);
    }
    // Everything that makes it a living thing: blotches, scales one by one, a dark back, a pale belly, and a shimmer
    s = true_s;
    h = true_h;
    float blotch = clouds(q3 * vec3(7.0, 9.0, 1.0) + who, 3);
    float hue = (whose - 0.5) * 0.22 + 0.16 * (blotch - 0.5);
    c = max(mix(c, c.gbr, max(hue, 0.0) * 0.35), 0.0);
    c = max(mix(c, c.brg, max(-hue, 0.0) * 0.35), 0.0);
    float facing = clamp(dot(at.view, f.normal), 0.0, 1.0);
    if (part == 0.0) {
        c *= 0.62 + 0.75 * blotch;
        c *= 1.0 + 0.16 * small_wander + 0.30 * tiny;
        // Rows of scales bend with the body, are smaller toward the tail, and none is quite like the next
        float small_ = 82.0 + 26.0 * s;
        vec2 cell = vec2(s * small_ + 1.6 * wide_wander + 0.6 * sin(h * 9.0), (h + 0.10 * s * s) * (small_ + 14.0) + 1.6 * (noise(q3 * 5.0 + who + 70.0) - 0.5));
        cell += 0.45 * vec2(noise(q3 * 60.0 + who), noise(q3 * 60.0 + who + 30.0));
        cell.x += 0.5 * mod(floor(cell.y), 2.0);
        vec2 id = floor(cell), at_ = fract(cell) - 0.5;
        float body_ = smoothstep(0.17, 0.24, s) * (1.0 - smoothstep(0.90, 1.0, s / 0.84));
        float rim = smoothstep(0.30, 0.52, length(at_ + vec2(0.16, 0.0))) * body_;
        float lit_ = random(id + who.xy);
        float worn = smoothstep(0.30, 0.65, noise(q3 * 11.0 + who + 15.0));
        c *= 1.0 - (0.05 + 0.17 * worn) * rim;
        c = mix(c, c * 1.35 + 0.05, 0.38 * lit_ * lit_ * lit_ * (1.0 - rim) * body_);
        // Each scale is tilted a little, so that some of them flash
        vec3 side_ = normalize(cross(f.normal, vec3(0, 1, 0)) + 1e-4);
        f.normal = normalize(f.normal + (side_ * at_.x + vec3(0, 1, 0) * at_.y) * 0.16 * body_ + 0.10 * (vec3(lit_, random(id + 5.0), random(id + 9.0)) - 0.5) * body_);
        // The back takes on the blue of the water, and the belly is pale
        float over = smoothstep(-0.02, 0.16, h), below = smoothstep(0.02, 0.17, -h);
        c = mix(c, c * vec3(0.42, 0.50, 0.62), 0.60 * over);
        c = mix(c, c * 0.72 + vec3(0.26, 0.25, 0.22), 0.42 * below * (0.6 + 0.8 * blotch));
        // The edge of the gill cover, pores on the head, and a line along the side
        float gill = bar(s - 0.9 * h * h + 0.01 * small_wander, 0.272, 0.004, 0.008) * (1.0 - smoothstep(0.06, 0.12, abs(h)));
        c *= 1.0 - 0.55 * gill;
        c *= 1.0 - 0.25 * (1.0 - body_) * spots(vec2(s, h) * 60.0, 0.16) * step(s, 0.3);
        float line = bar(h, 0.045 - 0.10 * (s - 0.3) * (s - 0.3) + 0.004 * tiny, 0.0022, 0.0025) * smoothstep(0.28, 0.34, s) * (0.4 + 0.6 * lit_);
        c *= 1.0 - 0.30 * line;
        vec3 shimmer = 0.5 + 0.5 * cos(6.28318 * (vec3(0.0, 0.33, 0.67) + 1.3 * facing + 0.6 * blotch + 0.25 * lit_));
        c += shimmer * (0.05 + 0.10 * lit_) * pow(1.0 - facing, 1.5) * body_;
        shine = clamp(shine + 0.25 * (lit_ - 0.4) + 0.25 * rim, 0.12, 0.8);
    } else if (fin > 0.5) {
        // Skin between rays: thinner and clearer toward the edge, with small tears and stains
        float across_ = part == 2.0 ? h * (1.3 - 0.75 * u) * 46.0 : part == 3.0 ? h * 60.0 / (0.25 + u) * 0.35 : (s + 0.35 * abs(h)) * 44.0;
        float ray = pow(0.5 + 0.5 * cos(6.28318 * (across_ + 0.25 * small_wander)), 3.0);
        c *= 0.60 + 0.55 * blotch;
        c = mix(c * 1.12, c * 0.55, ray * (1.0 - 0.45 * u));
        c = mix(c, c * 0.6 + vec3(0.10, 0.14, 0.17), 0.40 * smoothstep(0.35, 1.0, u) * (1.0 - ray));
        shine = 0.45 + 0.25 * ray;
        f.normal = normalize(f.normal + vec3(0, 1, 0) * 0.35 * (ray - 0.4) * (part == 2.0 ? 1.0 : 0.0) + normalize(cross(f.normal, vec3(0, 1, 0)) + 1e-4) * 0.35 * (ray - 0.4));
        // Rays end in points, with skin that hangs between them, and here and there a tear
        float end_ = 0.95 + (0.02 + 0.05 * noise(vec3(across_ * 0.21, whose * 30.0, 8.0))) * ray - 0.13 * noise(vec3(across_ * 0.35, whose * 50.0, 2.0)) - 0.04 * noise(vec3(across_ * 2.3, u * 9.0, whose));
        float tear = smoothstep(0.80, 0.86, noise(vec3(across_ * 0.8, whose * 70.0, 5.0))) * smoothstep(0.55, 0.9, u);
        f.base_color.a = u > end_ || tear > 0.5 * (1.4 - u) + 0.25 ? 0.0 : 1.0;
    }
    if (part == 4.0) {
        float a = atan(at.local.y - 0.05, at.local.z);
        float iris = smoothstep(0.30, 0.80, u);
        vec3 gold = k == 10 || k == 19 || k == 1 ? vec3(0.42, 0.24, 0.07) : vec3(0.80, 0.62, 0.28);
        gold *= 0.65 + 0.6 * noise(vec3(a * 7.0, u * 5.0, whose * 9.0));
        c = mix(gold * 0.35, gold, iris);
        c = mix(c, vec3(0.95, 0.80, 0.45), bar(u, 0.70, 0.035, 0.02) * 0.7);
        c = mix(c, vec3(0.002), smoothstep(0.735, 0.765, u));
        shine = 0.04;
    }
    c = clamp(c, 0.0, 1.0);
    c = mix(vec3(dot(c, vec3(0.25, 0.60, 0.15))), c, 0.78);  // skin is never as pure as paint
    f.base_color.rgb = c;
    f.roughness = shine;
    // Light shines through fins
    f.emissive = c * c * (part == 4.0 ? 0.0 : 0.01 + 0.06 * fin);
}

vec3 way(float a, vec3 slot, float own, float time) {
    float grow = mix(1.0, 0.25 + 0.95 * fract(own * 7.13), chaos);
    vec3 p = vec3(wide_x * grow * cos(a) + 0.18 * wide_x * sin(2.0 * a + 1.0), hills * sin(2.0 * a + 6.28 * own * chaos), wide_z * grow * sin(a) + 0.12 * wide_z * cos(3.0 * a));
    vec2 out_ = normalize(vec2(wide_z * cos(a), wide_x * sin(a)) + 1e-4);
    p.xz += out_ * slot.x;
    p.y += slot.y;
    float t = time * 0.55;
    p += dart * (vec3(noise(vec3(own * 90.0, t, 1.0)), noise(vec3(own * 90.0, t, 7.0)), noise(vec3(own * 90.0, t, 13.0))) - 0.5) * 2.0;
    return p;
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    vec3 middle = vec3(middle_x, middle_y, middle_z);
    vec3 slot = at.middle - middle;
    float own = random(floor(slot * 100.0));
    float mean = 0.5 * (wide_x + wide_z);
    float go = sign(speed);
    float hurry = mix(1.0, 0.75 + 0.5 * fract(own * 3.7), chaos);
    float a = phase + speed * hurry * at.time / mean - go * slot.z / mean + 6.28318 * own * chaos;
    vec3 here = way(a, slot, own, at.time);
    vec3 ahead = way(a + go * 0.12 / mean, slot, own, at.time + 0.12 / max(abs(speed), 0.05));
    vec3 forward = normalize(ahead - here + vec3(1e-5));
    // Fish hardly ever stand on their heads
    float level_ = max(length(forward.xz), 0.25);
    forward.y = clamp(forward.y * 0.6, -0.40 * level_, 0.40 * level_);
    forward = normalize(forward + vec3(1e-5, 0, 0));
    vec3 right = normalize(cross(forward, vec3(0, 1, 0)));
    vec3 up = cross(right, forward);

    vec3 l = position - at.middle;
    float s = at.local.z + 0.5;
    float scale_ = length(l) / max(length(at.local), 1e-4);
    float amount = 0.010 + 0.085 * s * s;
    float beat = wag * at.time * (0.8 + 0.4 * own) + own * 40.0;
    l.y *= 0.90 + 0.22 * fract(own * 5.7);
    l.x += amount * sin(5.2 * s - beat) * scale_;
    vec3 n = normalize(normal - vec3(0, 0, 1) * normal.x * amount * 5.2 * cos(5.2 * s - beat));
    position = middle + here + right * l.x + up * l.y - forward * l.z;
    normal = normalize(right * n.x + up * n.y - forward * n.z);
}

void surface(inout Surface f, Place at) { paint(f, at, species, random(floor((at.middle - vec3(middle_x, middle_y, middle_z)) * 100.0) + 5.0)); }
