// The screens of the ship. What they show follows the flight
uniform float kind = 0.0;     // 0 horizon, 1 map, 2 engines, 3 the ship, 4 the way to the moon, 5 the glass in front of the pilot
uniform float tilt = 0.0;     // degrees up
uniform float way = 0.0;      // degrees from north
uniform float height = 0.0;   // km
uniform float speed = 0.0;    // km/s
uniform float east = 0.0;     // km
uniform float south = 0.0;
uniform float push = 0.0;     // 0 to 1
uniform float lift = 0.0;
uniform float bright = 1.0;
uniform float open = 0.0;     // the door

const vec3 CYAN = vec3(0.16, 0.72, 0.86), AMBER = vec3(1.0, 0.48, 0.08), GREEN = vec3(0.20, 0.85, 0.36), WHITE = vec3(0.75, 0.82, 0.85), RED = vec3(1.0, 0.10, 0.04);
float px;       // the size of a pixel
float at_turn;  // how far the Earth has turned on the map

float line(vec2 p, vec2 a, vec2 b, float wide) {
    vec2 to = b - a;
    return 1.0 - smoothstep(wide, wide + px, length(p - a - to * clamp(dot(p - a, to) / dot(to, to), 0.0, 1.0)));
}
float ring(vec2 p, float r, float wide) { return 1.0 - smoothstep(wide, wide + px, abs(length(p) - r)); }
float block(vec2 p, vec2 low, vec2 high) {
    vec2 d = max(low - p, p - high);
    return 1.0 - smoothstep(0.0, px, max(d.x, d.y));
}
// A digit with seven bars, 0.6 wide and 1 high
float digit(vec2 p, int n) {
    const int BARS[10] = int[10](63, 6, 91, 79, 102, 109, 125, 7, 127, 111);
    int on = BARS[n];
    float w = 0.045, v = 0.0;
    if ((on & 1) != 0) v = max(v, line(p, vec2(0.10, 1.0), vec2(0.50, 1.0), w));
    if ((on & 2) != 0) v = max(v, line(p, vec2(0.55, 0.95), vec2(0.55, 0.55), w));
    if ((on & 4) != 0) v = max(v, line(p, vec2(0.55, 0.45), vec2(0.55, 0.05), w));
    if ((on & 8) != 0) v = max(v, line(p, vec2(0.10, 0.0), vec2(0.50, 0.0), w));
    if ((on & 16) != 0) v = max(v, line(p, vec2(0.05, 0.45), vec2(0.05, 0.05), w));
    if ((on & 32) != 0) v = max(v, line(p, vec2(0.05, 0.95), vec2(0.05, 0.55), w));
    if ((on & 64) != 0) v = max(v, line(p, vec2(0.10, 0.5), vec2(0.50, 0.5), w));
    return v;
}
// A number whose right end is at 0. Behind the point are this many digits
float number(vec2 p, float value, float size, int behind) {
    p /= size;
    float keep = px;
    px /= size;
    float v = 0.0, whole = floor(abs(value) * pow(10.0, float(behind)) + 0.5);
    int i = int(floor(-p.x / 0.85));
    if (i >= 0 && i < 7 && p.y > -0.2 && p.y < 1.2) {
        float from = pow(10.0, float(i));
        if (whole >= from || i <= behind) v = digit(vec2(p.x + 0.85 * float(i + 1) - 0.12, p.y), int(mod(floor(whole / from), 10.0)));
        if (behind > 0 && i == behind) v = max(v, 1.0 - smoothstep(0.06, 0.06 + px, length(vec2(p.x + 0.85 * float(i) + 0.05, p.y))));
    }
    px = keep;
    return v;
}
// Lines that look like words from some distance
float words(vec2 p, float size, float seed, float many) {
    vec2 cell = vec2(floor(p.x / (size * 0.55)), 0.0);
    if (p.x < 0.0 || cell.x >= many || p.y < 0.0 || p.y > size) return 0.0;
    float r = random(vec2(cell.x, seed));
    if (r < 0.16) return 0.0;
    vec2 in_ = vec2(fract(p.x / (size * 0.55)), p.y / size);
    // Soft edges, and where a letter is only a few pixels large, a bit of grey in its place. Otherwise the words flicker
    vec2 soft = px / size * vec2(1.8, 1.0);
    float a = smoothstep(0.2 - soft.x, 0.2 + soft.x, in_.x) * smoothstep(0.8 + soft.x, 0.8 - soft.x, in_.x);
    float middle = smoothstep(0.10 + soft.y, 0.10 - soft.y, abs(in_.y - 0.5));
    float side = smoothstep(0.38 + soft.x, 0.38 - soft.x, in_.x) + smoothstep(0.62 - soft.x, 0.62 + soft.x, in_.x) * step(0.45, r);
    float top = smoothstep(0.82 - soft.y, 0.82 + soft.y, in_.y), low = smoothstep(0.18 + soft.y, 0.18 - soft.y, in_.y);
    float letter = a * clamp(side + middle * step(0.3, r) + top * step(0.5, r) + low * step(r, 0.75), 0.0, 1.0);
    return 0.8 * mix(letter, 0.32, smoothstep(0.10, 0.30, px / size));
}

vec3 horizon(vec2 p) {
    float up = tilt / 38.0;
    float y = p.y + up, edge = smoothstep(-px, px, y);
    vec3 v = mix(vec3(0.10, 0.045, 0.012), vec3(0.008, 0.06, 0.16), edge) * step(abs(p.x), 1.0);
    v += WHITE * line(p, vec2(-1.0, -up), vec2(1.0, -up), 0.008);
    for (int i = -8; i <= 8; i++) {
        if (i == 0) continue;
        float h = float(i) * 10.0 / 38.0 - up, w = (i & 1) == 0 ? 0.26 : 0.14;
        if (abs(h) < 0.72) v += WHITE * 0.8 * max(line(p, vec2(-w, h), vec2(-0.06, h), 0.005), line(p, vec2(0.06, h), vec2(w, h), 0.005));
    }
    v += AMBER * 1.3 * max(max(line(p, vec2(-0.50, 0.0), vec2(-0.20, 0.0), 0.016), line(p, vec2(0.20, 0.0), vec2(0.50, 0.0), 0.016)), 1.0 - smoothstep(0.022, 0.022 + px, length(p)));
    // The compass below
    float along = p.x * 45.0 + way, step_ = abs(fract(along / 10.0 + 0.5) - 0.5) * 10.0 / 45.0;
    if (p.y < -0.74) v = vec3(0.006) + WHITE * (1.0 - smoothstep(0.006, 0.006 + px, step_)) * step(p.y, -0.78) * step(-0.90, p.y) * step(abs(p.x), 1.0);
    v += AMBER * line(p, vec2(0.0, -0.74), vec2(0.0, -0.94), 0.010);
    return v;
}
vec3 tapes(vec2 p, vec3 v) {
    // How fast on the left, and how high on the right
    for (int s = -1; s <= 1; s += 2) {
        float x = float(s) * 1.36;
        float inside = block(p, vec2(x - 0.32, -0.94), vec2(x + 0.32, 0.94));
        v = mix(v, vec3(0.006, 0.008, 0.010), inside);
        float value = s < 0 ? (speed < 0.35 ? speed * 3600.0 : speed * 1000.0) : (height < 10.0 ? height * 1000.0 : height);
        float unit = value < 100.0 ? 10.0 : value < 2000.0 ? 100.0 : value < 20000.0 ? 1000.0 : 20000.0;
        float here = p.y * 2.2 + value / unit, near = abs(fract(here * 5.0 + 0.5) - 0.5) / 11.0;
        v += WHITE * 0.7 * inside * (1.0 - smoothstep(0.005, 0.005 + px, near)) * step(float(s) * (p.x - x), -0.24) * step(0.0, here);
        v = mix(v, vec3(0.0), block(p, vec2(x - 0.30, -0.13), vec2(x + 0.30, 0.13)));
        v += CYAN * max(block(p, vec2(x - 0.32, -0.15), vec2(x + 0.32, 0.15)) - block(p, vec2(x - 0.305, -0.135), vec2(x + 0.305, 0.135)), 0.0);
        v += WHITE * 1.3 * number(p - vec2(x + 0.28, -0.07), value, value >= 99999.5 ? 0.105 : 0.135, 0);
    }
    return v;
}
vec3 map(vec2 p) {
    float a = radians(way);
    vec3 v = vec3(0.003, 0.010, 0.012);
    float space = smoothstep(40.0, 90.0, height);
    if (space < 1.0) {
        float scale = 0.45 + height * 1.4;
        vec2 q = vec2(p.x * cos(a) + p.y * sin(a), p.x * sin(a) - p.y * cos(a)) * scale + vec2(east, south);
        float land = clouds(vec3(q * 1.6 + 40.0, 3.0), 4) * 14.0, steep = fwidth(land) + 0.001;
        float lines = 1.0 - smoothstep(0.0, 1.0, (0.5 - abs(fract(land) - 0.5)) / steep / 1.2);
        lines *= 1.0 - smoothstep(0.25, 0.6, steep);
        vec2 grid = 0.5 - abs(fract(q) - 0.5);
        v += GREEN * (0.05 + 0.40 * lines + 0.02 * land / 14.0) * (1.0 - space) + CYAN * 0.18 * (1.0 - smoothstep(0.004, 0.008 * scale + 0.004, min(grid.x, grid.y))) * (1.0 - space);
    }
    if (space > 0.0) {
        // The Earth from far away, and the path around it
        float r = length(p);
        vec2 q = p / 0.56;
        float z = sqrt(max(0.0, 1.0 - dot(q, q)));
        float lon = atan(q.x, z) + at_turn, lat = asin(clamp(q.y, -1.0, 1.0));
        float land = smoothstep(0.52, 0.56, clouds(vec3(sin(lon) * cos(lat), sin(lat), cos(lon) * cos(lat)) * 2.3 + 5.0, 5));
        vec2 grid = 0.5 - abs(fract(vec2(lon, lat) * 3.8197) - 0.5);
        float net = 1.0 - smoothstep(0.02, 0.05, min(grid.x, grid.y));
        v += space * step(r, 0.56) * (mix(vec3(0.004, 0.035, 0.07), GREEN * 0.28, land) + CYAN * 0.25 * net) + space * CYAN * ring(p, 0.56, 0.007);
        vec2 path = vec2(p.x, p.y * 2.6 + p.x * 0.5);
        float before = step(0.56, r) + step(path.y, 0.0);
        v += space * AMBER * (1.0 - smoothstep(0.012, 0.012 + px * 2.0, abs(length(path) - 0.86))) * min(before, 1.0);
    }
    v += AMBER * 1.4 * max(max(line(p, vec2(0.0, 0.10), vec2(-0.06, -0.06), 0.011), line(p, vec2(0.0, 0.10), vec2(0.06, -0.06), 0.011)), line(p, vec2(-0.06, -0.06), vec2(0.06, -0.06), 0.011)) * (1.0 - space);
    v += CYAN * 0.35 * max(ring(p, 0.45, 0.003), ring(p, 0.85, 0.003)) * (1.0 - space);
    v += CYAN * words(p - vec2(-1.62, 0.78), 0.10, 3.0, 9.0) + WHITE * number(p - vec2(1.62, -0.90), mod(way + 360.0, 360.0), 0.13, 0);
    return v;
}
vec3 engines(vec2 p) {
    vec3 v = vec3(0.004, 0.007, 0.010);
    // Two dials for the large engines
    for (int s = -1; s <= 1; s += 2) {
        vec2 q = p - vec2(float(s) * 0.50 - 0.55, 0.28);
        float a = (atan(q.x, q.y) + 2.3) / 4.6, here = step(0.0, a) * step(a, 1.0), full = clamp(push + 0.03 + 0.012 * sin(at_turn * 40.0 + float(s)), 0.0, 1.0);
        v += here * ring(q, 0.38, 0.035) * mix(vec3(0.02, 0.035, 0.04), a > 0.85 ? RED : CYAN, step(a, full));
        v += WHITE * 0.6 * here * ring(q, 0.45, 0.004) + WHITE * number(q - vec2(0.17, -0.07), full * 100.0, 0.15, 0);
        v += CYAN * words(q - vec2(-0.16, -0.36), 0.08, float(s) + 5.0, 7.0);
    }
    // Four small ones, as bars
    for (int i = 0; i < 4; i++) {
        float x = -1.36 + 0.34 * float(i), full = clamp(lift * (0.9 + 0.08 * sin(at_turn * 55.0 + float(i) * 2.0)) + 0.02, 0.0, 1.0);
        v += block(p, vec2(x, -0.86), vec2(x + 0.22, -0.34)) * mix(vec3(0.02, 0.035, 0.04), full > 0.9 ? AMBER : GREEN, step(p.y, -0.86 + 0.52 * full)) * (0.5 + 0.5 * step(0.25, fract(p.y * 24.0)));
    }
    // A curve of the last seconds
    vec2 q = p - vec2(0.42, 0.10);
    float box_ = block(p, vec2(0.40, 0.08), vec2(1.62, 0.86));
    float wave = 0.10 + 0.56 * push + 0.05 * noise(vec2((q.x + at_turn * 2.0) * 9.0, 1.0)) + 0.03 * noise(vec2((q.x + at_turn * 2.0) * 31.0, 4.0));
    v += box_ * (CYAN * 0.10 * step(0.95, fract(q.x * 6.0)) + CYAN * 0.10 * step(0.93, fract(q.y * 6.0)) + GREEN * (1.0 - smoothstep(0.008, 0.008 + 2.0 * px, abs(q.y - wave))) + GREEN * 0.10 * step(q.y, wave));
    for (int i = 0; i < 5; i++) {
        float y = -0.08 - 0.18 * float(i);
        v += WHITE * 0.7 * words(p - vec2(0.42, y), 0.085, float(i) + 11.0, 13.0);
        v += (i == 3 && lift > 0.1 ? AMBER : GREEN) * number(p - vec2(1.62, y), 96.0 - 7.0 * float(i) + 3.0 * noise(vec2(at_turn * 3.0, float(i))) - 20.0 * push * float(i & 1), 0.095, 1);
    }
    return v;
}
vec3 body(vec2 p) {
    // The ship from above, with a light for each part
    vec3 v = vec3(0.004, 0.007, 0.010);
    vec2 q = vec2(abs(p.x + 0.72), p.y);
    float shape = max(max(line(q, vec2(0.0, 0.86), vec2(0.13, 0.76), 0.008), line(q, vec2(0.13, 0.76), vec2(0.22, 0.42), 0.008)), max(line(q, vec2(0.22, 0.42), vec2(0.22, -0.52), 0.008), line(q, vec2(0.22, -0.52), vec2(0.0, -0.74), 0.008)));
    shape = max(shape, max(line(q, vec2(0.26, -0.18), vec2(0.38, -0.18), 0.008), max(line(q, vec2(0.38, -0.10), vec2(0.38, -0.80), 0.008), line(q, vec2(0.50, -0.10), vec2(0.50, -0.80), 0.008))));
    shape = max(shape, max(line(q, vec2(0.38, -0.80), vec2(0.50, -0.80), 0.008), line(q, vec2(0.38, -0.10), vec2(0.50, -0.10), 0.008)));
    v += CYAN * shape;
    v += block(q, vec2(0.40, -0.78), vec2(0.48, -0.78 + 0.62 * push)) * CYAN * 1.2;
    v += block(vec2(p.x + 0.72, p.y), vec2(-0.25, -0.22), vec2(-0.19, 0.08)) * mix(GREEN, RED * (0.6 + 0.4 * sin(at_turn * 60.0)), step(0.02, open));
    for (int i = 0; i < 8; i++) {
        float y = 0.72 - 0.20 * float(i);
        bool door = i == 2 && open > 0.02;
        v += WHITE * 0.7 * words(p - vec2(0.12, y), 0.095, float(i) + 31.0, 15.0) + (door ? RED : GREEN) * block(p, vec2(1.32, y), vec2(1.54, y + 0.095)) * (0.45 + 0.2 * random(vec2(float(i), 3.0)));
    }
    return v;
}
vec3 journey(vec2 p) {
    // From the Earth to the moon. The scale is not even, or the first half of the way would be a dot
    vec3 v = vec3(0.004, 0.007, 0.010);
    vec2 from = vec2(-1.15, -0.30), to = vec2(1.20, 0.36);
    v += mix(vec3(0.01, 0.07, 0.14), CYAN * 0.5, step(0.5, clouds(vec3((p - from) * 6.0, 2.0), 4))) * (1.0 - smoothstep(0.26, 0.26 + px, length(p - from))) + CYAN * ring(p - from, 0.27, 0.006);
    v += vec3(0.10, 0.10, 0.095) * (0.5 + noise(p * 22.0)) * (1.0 - smoothstep(0.12, 0.12 + px, length(p - to))) + WHITE * ring(p - to, 0.13, 0.006);
    float u = clamp((p.x - from.x) / (to.x - from.x), 0.0, 1.0), y = from.y + (to.y - from.y) * u + 0.42 * sin(u * 3.1416) * (1.0 - 0.3 * u);
    float done = clamp(log(1.0 + height) / log(384000.0), 0.0, 1.0);
    float near = abs(p.y - y) / 1.25;
    v += (1.0 - smoothstep(0.007, 0.007 + px, near)) * step(0.28, length(p - from)) * step(0.14, length(p - to)) * (u < done ? AMBER : WHITE * 0.35 * step(0.5, fract(u * 30.0)));
    vec2 here = vec2(from.x + (to.x - from.x) * done, from.y + (to.y - from.y) * done + 0.42 * sin(done * 3.1416) * (1.0 - 0.3 * done));
    v += AMBER * 1.5 * (1.0 - smoothstep(0.030, 0.030 + px, length(p - here))) + AMBER * 0.5 * ring(p - here, 0.05 + 0.06 * fract(at_turn * 8.0), 0.005);
    v += WHITE * number(p - vec2(1.56, -0.86), height, 0.17, 0) + CYAN * words(p - vec2(0.15, -0.62), 0.085, 51.0, 12.0) + CYAN * words(p - vec2(-1.56, 0.76), 0.10, 52.0, 14.0);
    return v;
}
vec3 glass(vec2 p) {
    float up = tilt / 30.0;
    float v = 0.0;
    for (int i = -3; i <= 3; i++) {
        float h = float(i) * 10.0 / 30.0 - up, w = i == 0 ? 0.85 : 0.36;
        if (abs(h) < 0.8) v = max(v, max(line(p, vec2(-w, h), vec2(-0.14, h), 0.006), line(p, vec2(0.14, h), vec2(w, h), 0.006)));
    }
    v = max(v, max(ring(p, 0.055, 0.007), max(line(p, vec2(-0.16, 0.0), vec2(-0.06, 0.0), 0.007), line(p, vec2(0.06, 0.0), vec2(0.16, 0.0), 0.007))));
    float fast = speed < 0.35 ? speed * 3600.0 : speed, high = height < 10.0 ? height * 1000.0 : height;
    v = max(v, max(number(p - vec2(-1.06, -0.09), fast, 0.20, speed < 0.35 ? 0 : 1), number(p - vec2(1.66, -0.09), high, high >= 99999.5 ? 0.15 : 0.20, 0)));
    return GREEN * v;
}

void surface(inout Surface s, Place at) {
    int k = int(kind + 0.5);
    vec2 p = vec2(at.uv.x - 0.5, 0.5 - at.uv.y) * 2.0;
    p.x *= k == 3 || k == 4 ? 1.72 : k == 5 ? 1.87 : 1.80;  // how much wider than high they are
    px = max(length(fwidth(p)) * 0.8, 0.002);
    at_turn = at.time * 0.05;
    vec3 v = k == 0 ? tapes(p, horizon(p)) : k == 1 ? map(p) : k == 2 ? engines(p) : k == 3 ? body(p) : k == 4 ? journey(p) : glass(p);
    s.base_color.rgb = vec3(0.004);
    s.roughness = 0.25;
    if (k == 5) s.base_color.a = clamp(max(v.r, max(v.g, v.b)) * 0.9 + 0.02, 0.0, 1.0);
    s.emissive = v * bright;
}
