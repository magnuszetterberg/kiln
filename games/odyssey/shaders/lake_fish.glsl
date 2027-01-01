// The movement is that of games/reef, see shoal.glsl there.
// A shoal. Each fish is a copy with a place of its own, and this moves them all along a closed way, without any script.
// Where a copy is, from the middle of the shoal: X is how far beside the way it swims, Y above it, and Z behind the first.
uniform float species = 0.0;   // 0 perch, 1 roach, 2 pike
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

// The colors of fish from a lake. In the mesh, a fish is 1 m long, its nose is at Z -0.5, and Y is up. The whole part of V is 0 for
// the body, 1 for fins, 2 for the tail, 3 for the side fins, and 4 for eyes. U goes from the nose to the tail, and along fins.
float bar(float x, float middle, float half_width, float soft) { return 1.0 - smoothstep(half_width - soft, half_width + soft * 1.6, abs(x - middle)); }

void paint(inout Surface f, Place at, float whose) {
    float part = floor(at.uv.y), u = at.uv.x, h = at.local.y, s = at.local.z + 0.5;
    bool fin = part > 0.5 && part < 3.5;
    vec3 who = vec3(whose * 37.0, whose * 91.0, sign(at.local.x) * 3.7 * step(part, 0.5)), q = vec3(s, h, 0.0);
    float wide_ = noise(q * 6.0 + who) - 0.5, small_ = noise(q * 21.0 + who) - 0.5, tiny = noise(q * 75.0 + who) - 0.5;
    float back = smoothstep(-0.01, 0.11, h + 0.03 * wide_), belly = smoothstep(0.035, 0.10, -h + 0.02 * wide_);
    vec3 c;
    float shine = 0.34;
    if (species < 0.5) {  // perch: dark wedges on brass, and red fins below
        vec3 flank = mix(vec3(0.205, 0.180, 0.058), vec3(0.120, 0.130, 0.048), smoothstep(-0.05, 0.05, h + 0.05 * wide_));
        c = mix(flank, vec3(0.026, 0.034, 0.014), smoothstep(0.02, 0.115, h + 0.04 * wide_));
        c = mix(c, vec3(0.30, 0.285, 0.20), smoothstep(0.065, 0.115, -h + 0.03 * wide_));
        float bars = 0.0, rough_ = s + 0.030 * wide_ + 0.016 * small_ + 0.006 * tiny;
        for (int i = 0; i < 7; ++i) {
            vec2 of = vec2(float(i), floor(whose * 999.0));
            float place = 0.275 + 0.097 * float(i) + 0.030 * (random(of) - 0.5) - 0.10 * h * (random(of + 3.0) - 0.3);
            float long_ = mix(-0.085, 0.01, random(of + 5.0) * step(0.5, mod(float(i), 2.0)));  // every other one is short
            float thick = mix(0.006, 0.030, smoothstep(long_, 0.09, h)) * (0.7 + 0.6 * random(of + 7.0));
            bars = max(bars, bar(rough_, place, thick, 0.011) * smoothstep(long_ - 0.02, long_ + 0.05, h) * (0.65 + 0.35 * random(of + 9.0)));
        }
        c = mix(c, vec3(0.016, 0.021, 0.010), 0.88 * bars);
        c = mix(c, vec3(0.085, 0.085, 0.035), 0.6 * (1.0 - smoothstep(0.10, 0.22, s)) * smoothstep(-0.06, 0.02, h));  // the head is darker
        shine = 0.46;
        if (fin) {
            vec3 red = mix(vec3(0.13, 0.085, 0.032), vec3(0.24, 0.062, 0.022), smoothstep(0.1, 0.7, u + 0.4 * wide_));
            c = h > 0.02 && part < 1.5 ? vec3(0.065, 0.066, 0.034) : red;
            if (part > 1.5 && part < 2.5) c = mix(vec3(0.085, 0.070, 0.030), red, smoothstep(0.15, 0.75, u - 2.0 * h));  // the tail is reddest below
            if (part > 2.5) c = vec3(0.21, 0.145, 0.055);
            if (part < 1.5 && h > 0.02) c = mix(c, vec3(0.010), bar(s, 0.56, 0.035, 0.02) * 0.9);
        }
    } else if (species < 1.5) {  // roach: silver with a blue back
        c = mix(vec3(0.37, 0.39, 0.36), vec3(0.055, 0.095, 0.105), back);
        c = mix(c, vec3(0.42, 0.42, 0.37), belly);
        shine = 0.27;
        if (fin) c = h > 0.0 && part < 1.5 ? vec3(0.22, 0.17, 0.12) : part > 1.5 && part < 2.5 ? vec3(0.27, 0.16, 0.10) : vec3(0.21, 0.085, 0.045);
    } else {  // pike: pale spots in rows on green
        c = mix(vec3(0.16, 0.185, 0.060), vec3(0.035, 0.050, 0.018), smoothstep(0.0, 0.07, h));
        vec2 cell = vec2(s * 27.0, h * 46.0 + 1.5 * sin(s * 9.0) * 0.3);
        cell.x += 0.5 * mod(floor(cell.y), 2.0);
        vec2 id = floor(cell), gap = (fract(cell) - 0.5 - 0.3 * (vec2(random(id + who.xy), random(id + 9.0)) - 0.5)) * vec2(0.62, 1.0);
        c = mix(c, vec3(0.30, 0.30, 0.14), 0.75 * (1.0 - smoothstep(0.16, 0.30, length(gap))) * smoothstep(0.24, 0.30, s) * step(0.15, random(id + 4.0)));
        c = mix(c, vec3(0.34, 0.33, 0.24), smoothstep(0.030, 0.055, -h));
        if (fin) c = mix(vec3(0.20, 0.135, 0.055), vec3(0.040, 0.040, 0.019), 0.85 * smoothstep(0.42, 0.66, noise(vec3(s * 44.0, h * 52.0, whose * 9.0))));
    }
    // What makes it a living thing: blotches, scales one by one, and a shimmer that changes with the view
    c *= (0.62 + 0.76 * clouds(q * vec3(7.0, 9.0, 1.0) + who, 3)) * (1.0 + 0.5 * small_ + 0.5 * tiny);
    float facing = clamp(dot(at.view, f.normal), 0.0, 1.0);
    if (part < 0.5) {
        float many = species > 1.5 ? 130.0 : species > 0.5 ? 62.0 : 92.0;
        vec2 cell = vec2(s * many + 1.6 * wide_, (h + 0.10 * s * s) * (many + 10.0));
        cell.x += 0.5 * mod(floor(cell.y), 2.0);
        vec2 id = floor(cell), at_ = fract(cell) - 0.5;
        float near_ = 1.0 - smoothstep(0.3, 0.9, fwidth(cell.x) + fwidth(cell.y));
        float body_ = smoothstep(0.20, 0.27, s) * near_;
        float rim = smoothstep(0.30, 0.52, length(at_ + vec2(0.16, 0.0))) * body_, lit_ = random(id + who.xy);
        c *= 1.0 - 0.28 * rim;
        c = mix(c, c * 1.35 + 0.04, 0.4 * lit_ * lit_ * (1.0 - rim) * body_);
        vec3 side_ = normalize(cross(f.normal, vec3(0, 1, 0)) + 1e-4);
        f.normal = normalize(f.normal + (side_ * at_.x + vec3(0, 1, 0) * at_.y) * 0.16 * body_ + 0.10 * (vec3(lit_, random(id + 5.0), random(id + 9.0)) - 0.5) * body_);
        c *= 1.0 - 0.5 * bar(s - 0.9 * h * h + 0.01 * small_, 0.235, 0.004, 0.008) * (species > 1.5 ? 0.7 * (1.0 - smoothstep(0.005, 0.032, abs(h + 0.008))) : 1.0 - smoothstep(0.05, 0.11, abs(h)));
        c += (0.5 + 0.5 * cos(6.28318 * (vec3(0.0, 0.33, 0.67) + 1.3 * facing + 0.25 * lit_))) * 0.06 * pow(1.0 - facing, 1.5) * body_;
        // From further away, patches of scales that lie a bit differently are all that is left of them
        f.normal = normalize(f.normal + (side_ * small_ + vec3(0, 1, 0) * (noise(q * 24.0 + who + 7.0) - 0.5)) * 0.30 + (side_ * tiny + vec3(0, 1, 0) * (noise(q * 70.0 + who + 7.0) - 0.5)) * 0.24);
        c *= 1.0 - 0.6 * bar(h + 0.022 + 0.35 * max(s - 0.02, 0.0), 0.0, 0.0025, 0.004) * (1.0 - smoothstep(0.075, 0.095, s));  // the mouth
        c *= 1.0 - (species > 1.5 ? 0.12 : 0.35) * smoothstep(0.25, 0.235, s) * smoothstep(0.205, 0.235, s);  // the edge of the gills
        shine = clamp(shine + 0.25 * (lit_ - 0.4) * body_ + 0.30 * small_ + 0.25 * tiny, 0.16, 0.8);
        f.metallic = (species < 0.5 ? 0.40 : species < 1.5 ? 0.50 : 0.15) * (1.0 - 0.8 * back) * (1.0 - belly) * smoothstep(0.16, 0.28, s);  // scales are mirrors
    } else if (fin) {
        // Skin between rays, with ragged ends
        float across_ = part == 2.0 ? h * (1.3 - 0.75 * u) * 46.0 : part == 3.0 ? h * 60.0 / (0.25 + u) * 0.35 : (s + 0.35 * abs(h)) * 44.0;
        float ray = pow(0.5 + 0.5 * cos(6.28318 * (across_ + 0.25 * small_)), 3.0);
        c = mix(c * 1.12, c * 0.55, ray * (1.0 - 0.45 * u));
        shine = 0.6;
        float end_ = 0.97 - 0.13 * noise(vec3(across_ * 0.35, whose * 50.0, 2.0)) + 0.03 * ray;
        f.base_color.a = u > end_ ? 0.0 : 1.0;
        f.emissive = c * c * 0.05;
    } else {
        vec3 ring = species < 0.5 ? vec3(0.50, 0.34, 0.08) : species < 1.5 ? vec3(0.62, 0.09, 0.02) : vec3(0.55, 0.45, 0.10);
        c = mix(ring * (0.5 + 0.7 * smoothstep(0.3, 0.8, u)), vec3(0.002), smoothstep(0.72, 0.76, u));
        shine = 0.04;
    }
    f.base_color.rgb = clamp(c, 0.0, 1.0);
    f.roughness = shine;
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

void surface(inout Surface f, Place at) { paint(f, at, random(floor((at.middle - vec3(middle_x, middle_y, middle_z)) * 100.0) + 5.0)); }
