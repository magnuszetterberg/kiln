// All animals that are not fish: how they move, and what they look like. tools/animals.py makes their shapes.
// The whole part of V is a part of the body: 0 body, 1 legs, fins, or arms, 2 something special, 3 eyes, 4 a lower jaw.
uniform float creature = 0.0;  // the number of its kind, see tools/make_scene.py
uniform float yaw = 0.0;       // degrees that it is turned, as in its transform
uniform float beat = 0.0;      // how far its movement has come, in radians. Scripts of those that travel change it
uniform float effort = 1.0;
uniform float size = 1.0;
uniform float open = 1.0;      // 0 is hidden, for clams and eels in the sand
uniform float red = 0.5;
uniform float green = 0.5;
uniform float blue = 0.5;
uniform float mark_red = 1.0;
uniform float mark_green = 1.0;
uniform float mark_blue = 1.0;

const float CRAB = 0.0, SHRIMP = 1.0, STARFISH = 2.0, URCHIN = 3.0, CLAM = 4.0, TURTLE = 5.0, MANTA = 6.0, STINGRAY = 7.0,
            SHARK = 8.0, JELLYFISH = 9.0, MORAY = 10.0, OCTOPUS = 11.0, EELS = 12.0, CUCUMBER = 13.0, SLUG = 14.0;

// How far a place moves, in the space of the mesh. X is right, Y up, and -Z forward
vec3 moved(vec3 l, vec2 uv, float now, float self) {
    float part = floor(uv.y), whim = fract(uv.y) / 0.9, u = uv.x;
    vec3 d = vec3(0.0);
    if (creature == CRAB) {
        if (part == 1.0) {  // legs step one after the other
            float step_ = beat + whim * 6.28;
            d = vec3(0.012 * sin(step_), 0.014 * max(cos(step_), 0.0), 0.004 * sin(step_)) * u * effort;
        } else if (part == 2.0) {
            d = vec3(0.0, 0.004, 0.006) * u * sin(now * 1.3 + self * 9.0 + sign(l.x) * 1.4);
        } else {
            d.y = 0.0015 * sin(now * 2.0 + self * 9.0);
        }
    } else if (creature == SHRIMP) {
        if (part == 2.0) d = 0.012 * u * u * vec3(sin(now * 1.7 + whim * 20.0), 0.8 * sin(now * 2.3 + whim * 31.0), cos(now * 1.4 + whim * 17.0));
        else d.x = 0.002 * sin(now * 1.1 + self * 20.0);
        if (part == 1.0) d.z = 0.002 * sin(now * 5.0 + whim * 30.0) * u;
    } else if (creature == URCHIN) {
        if (part == 1.0) d = 0.016 * u * u * vec3(sin(now * 0.9 + whim * 40.0), 0.0, cos(now * 0.7 + whim * 53.0));
    } else if (creature == CLAM) {
        float shut = 1.0 - open;
        // The shells move together, and the mantle pulls in between them
        d.z = -l.z * shut * (part == 2.0 ? 0.80 : 0.34) * smoothstep(-0.03, 0.2, l.y);
        if (part == 2.0) {
            d.y = -0.075 * shut;
            d += vec3(0.0, 0.003, 0.004) * u * sin(now * 1.1 + l.x * 26.0) * open;
        }
    } else if (creature == TURTLE) {
        if (part == 1.0 && u > 0.0) {
            bool front = l.z < 0.12;
            float phase = beat - u * 1.1;
            if (front) d = vec3(-sign(l.x) * 0.10 * u * u * abs(sin(phase)), 0.30 * u * (0.3 + 0.7 * u) * sin(phase), 0.13 * u * cos(phase)) * effort;
            else d = vec3(0.0, 0.05, 0.03) * u * sin(beat * 0.5 + sign(l.x)) * effort;
        }
        d.y += 0.012 * sin(beat - 1.6);
    } else if (creature == MANTA) {
        float x = abs(l.x);
        if (part != 1.0) {
            float phase = beat - x * 1.25 - l.z * 0.5;
            d.y = (0.24 * x * x * sin(phase) + 0.05 * x * x) * effort;
            d.x = -sign(l.x) * 0.10 * x * x * abs(sin(phase)) * effort;
        } else {
            d.x = 0.10 * u * u * sin(now * 0.8 - u * 3.0);
        }
        d.y += 0.03 * sin(beat - 2.0);
    } else if (creature == STINGRAY) {
        if (part == 0.0) d.y = 0.045 * pow(u, 1.6) * sin(beat + l.z * 24.0 + 0.4 * sign(l.x)) * effort;
        else if (part == 1.0) d.x = 0.03 * u * u * sin(beat * 0.4 - u * 3.0);
    } else if (creature == SHARK) {
        float s = clamp((l.z + 0.85) / 1.7, 0.0, 1.0);
        d.x = (0.012 + 0.115 * s * s) * sin(4.6 * s - beat) * effort;
    } else if (creature == JELLYFISH) {
        // The bell closes quickly and opens slowly, and everything below follows later
        float pulse = pow(0.5 + 0.5 * sin(beat), 2.0), after = pow(0.5 + 0.5 * sin(beat - 1.2 - 2.4 * u), 2.0);
        if (part == 0.0) {
            d.xz = -l.xz * 0.30 * pulse * u * u;
            d.y = -0.020 * pulse * u + 0.012 * pulse;
        } else {
            d.xz = (part == 1.0 ? -l.xz * 0.28 * pulse * (1.0 - u) : vec2(0.0)) + (0.050 * u + 0.05 * u * u) * vec2(sin(now * 0.7 - u * 4.0 + whim * 3.0), cos(now * 0.6 - u * 3.6 + whim * 4.0));
            d.y = 0.035 * after * u - 0.012 * pulse * (1.0 - u);
        }
    } else if (creature == MORAY) {
        // The head looks around, the rest is stuck in the rock, and the jaw never stands still, because it breathes with it
        float s = clamp((l.z + 0.36) / 1.0, 0.0, 1.0), lead = (1.0 - s) * (1.0 - s);
        d.x = 0.10 * lead * sin(now * 0.45 + self * 9.0 + s * 2.0) + 0.03 * lead * sin(now * 1.1 + s * 5.0);
        d.y = 0.045 * lead * sin(now * 0.33 + self * 5.0);
        d.z = 0.05 * sin(now * 0.21 + self * 3.0);
        if (part == 4.0) d.y -= 0.020 * (1.0 - u) * (0.65 + 0.5 * sin(now * 1.7));
    } else if (creature == OCTOPUS) {
        float breath = sin(now * 1.2);
        if (part == 0.0 && l.z > 0.02) d = (l - vec3(0.0, 0.10, 0.075)) * 0.05 * breath;
        else if (part == 1.0 || part == 2.0) d = vec3(0.012 * sin(now * 0.8 + 9.0 * u + 9.0 * l.x), 0.008 * u * (1.0 + sin(now * 0.6 + 40.0 * l.z)), 0.012 * cos(now * 0.7 + 8.0 * u + 9.0 * l.z)) * u;
    } else if (creature == EELS) {
        float down = 1.0 - smoothstep(0.0, 1.0, open);
        float high = clamp(l.y * 2.6, 0.0, 1.0);
        d.xz = high * high * (0.030 * vec2(sin(now * 0.9 + l.x * 7.0), cos(now * 0.7 + l.z * 7.0)) + vec2(0.025, 0.0)) * open;
        d.y = -0.46 * down * (0.8 + 0.2 * sin(l.x * 70.0 + l.z * 50.0));
    } else if (creature == SLUG) {
        if (part == 2.0) d.y = 0.0022 * u * sin(now * 2.2 + 10.0 * atan(l.x, l.z));
        else if (part == 1.0) d.xz = 0.0015 * u * vec2(sin(now * 1.3 + whim * 9.0), cos(now * 1.1 + whim * 9.0));
    }
    return d;
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    float turn = radians(yaw), c = cos(turn), s = sin(turn);
    float self = fract(at.middle.x * 3.7 + at.middle.z * 5.3) * step(1.5, abs(creature - 6.5));
    vec3 d = moved(at.local, at.uv, at.time, self) * size;
    position += vec3(c * d.x + s * d.z, d.y, -s * d.x + c * d.z);
}

float cells(vec3 p, out float who) {
    vec3 cell = floor(p - 0.5);
    float best = 9.0, second = 9.0;
    for (int i = 0; i < 8; ++i) {
        vec3 c = cell + vec3(i & 1, (i >> 1) & 1, i >> 2);
        vec3 gap = c + 0.25 + 0.5 * vec3(random(c), random(c + 31.7), random(c + 77.1)) - p;
        float far = dot(gap, gap);
        if (far < best) { second = best; best = far; who = random(c + 11.0); }
        else second = min(second, far);
    }
    return sqrt(second) - sqrt(best);  // 0 on the borders of cells
}

float dots(vec3 p, float radius) {
    vec3 cell = floor(p);
    vec3 gap = fract(p) - 0.5 - 0.4 * (vec3(random(cell), random(cell + 5.0), random(cell + 9.0)) - 0.5);
    float r = radius * (0.6 + 0.6 * random(cell + 21.0));
    return 1.0 - smoothstep(r - 0.06, r + 0.08, length(gap));
}

void surface(inout Surface f, Place at) {
    vec3 l = at.local;
    float part = floor(at.uv.y), whim = fract(at.uv.y) / 0.9, u = at.uv.x, who = 0.0;
    vec3 main_ = vec3(red, green, blue), mark = vec3(mark_red, mark_green, mark_blue), c = main_;
    float rough = 0.5, h = 0.5, deep = 0.002, glow = 0.04, clear = 1.0;
    float blotch = clouds(l * 9.0 / max(size, 0.3), 3), tiny = noise(l * 260.0);
    float over = clamp(at.normal.y, 0.0, 1.0);
    if (creature == CRAB) {
        float knobs = noise(l * 420.0);
        c = mix(main_, mark, 0.55 * smoothstep(0.45, 0.75, noise(l * 110.0)) + (part == 1.0 ? 0.5 * step(0.55, fract(u * 3.0)) : 0.0));
        if (part == 2.0) c = mix(c, vec3(0.92, 0.88, 0.80), smoothstep(0.82, 0.95, u));
        h = knobs; deep = 0.0012; rough = 0.32 + 0.35 * knobs;
    } else if (creature == SHRIMP) {
        float back = 1.0 - smoothstep(0.0010, 0.0022, abs(l.x));
        c = mix(vec3(0.95, 0.62, 0.22), vec3(0.80, 0.03, 0.03), smoothstep(0.012, 0.016, l.y));
        c = mix(c, vec3(1.0), back * step(0.016, l.y));
        if (part == 2.0) c = vec3(1.0);
        if (part == 1.0) c = vec3(0.98, 0.75, 0.45);
        h = 0.5 + 0.5 * sin(l.z * 900.0); deep = 0.0002; rough = 0.22; glow = 0.10;
    } else if (creature == STARFISH) {
        float grain = noise(l * 330.0);
        c = main_ * (0.65 + 0.7 * blotch);
        if (part == 2.0) c = mark;
        c = mix(c, mark, 0.45 * smoothstep(0.62, 0.8, noise(l * 150.0)));
        h = grain; deep = 0.0014; rough = 0.72 - 0.2 * grain;
    } else if (creature == URCHIN) {
        c = part == 1.0 ? mix(main_, mark, step(0.5, fract(u * 5.0 + 0.3 * whim)) * 0.35) : mix(main_, vec3(0.05, 0.35, 0.95), dots(l * 90.0, 0.30));
        rough = part == 1.0 ? 0.28 : 0.6; h = tiny; deep = 0.0006;
    } else if (creature == CLAM) {
        if (part == 2.0) {  // the mantle: no two have the same, with rows of small eyes
            float veins = noise(vec3(l.x * 26.0, l.y * 40.0, l.z * 40.0) + 3.0 * noise(l * 30.0));
            c = mix(main_, mark, smoothstep(0.42, 0.62, veins));
            c = mix(c, vec3(0.02, 0.03, 0.08), 0.7 * dots(vec3(l.x * 90.0, u * 7.0, 1.5), 0.26) * smoothstep(0.5, 0.9, u));
            c *= 0.55 + 0.75 * u;
            vec3 shimmer = 0.5 + 0.5 * cos(6.28318 * (vec3(0.0, 0.33, 0.67) + 1.2 * dot(at.view, at.normal) + veins));
            c += 0.16 * shimmer * mark;
            h = veins; rough = 0.24; glow = 0.22;
        } else {
            float rings = noise(vec3(l.x * 9.0, l.y * 70.0, l.z * 9.0));
            c = mix(vec3(0.72, 0.68, 0.58), vec3(0.38, 0.28, 0.32), smoothstep(0.35, 0.75, blotch + 0.4 * rings - 0.2));
            c = mix(c, vec3(0.25, 0.35, 0.15), 0.5 * smoothstep(0.55, 0.8, noise(l * 24.0)));
            h = 0.6 * rings + 0.4 * tiny; deep = 0.006; rough = 0.85 - 0.25 * rings;
        }
    } else if (creature == TURTLE) {
        float edge = part == 0.0 ? cells(vec3(l.x * 7.5, 1.5, l.z * 7.5 + 0.3), who) : cells(l * (part == 1.0 ? 30.0 : 9.0), who);
        float seam = 1.0 - smoothstep(0.02, part == 0.0 ? 0.07 : 0.16, edge);
        if (part == 0.0) {  // plates with rays from their middle
            float rays = noise(vec3(l.x * 38.0, who * 50.0, l.z * 14.0)) + 0.35 * noise(l * 90.0);
            c = mix(vec3(0.10, 0.075, 0.03), vec3(0.50, 0.34, 0.10), smoothstep(0.40, 0.95, rays));
            c = mix(c, vec3(0.16, 0.24, 0.07), 0.45 * smoothstep(0.45, 0.75, blotch));  // algae
            c = mix(c, vec3(0.62, 0.52, 0.28), 0.65 * seam);
            h = 1.0 - seam + 0.25 * rays; deep = 0.006; rough = 0.42 + 0.35 * blotch;
        } else if (part == 1.0) {
            c = mix(vec3(0.17, 0.15, 0.08) * (0.7 + 0.7 * who), vec3(0.80, 0.72, 0.46), 0.85 * seam);
            c = mix(c, vec3(0.78, 0.72, 0.50), 0.65 * (1.0 - smoothstep(-0.5, 0.2, at.normal.y)));
            h = 1.0 - seam; deep = 0.003; rough = 0.55 - 0.15 * who;
        } else {
            c = vec3(0.84, 0.76, 0.50) * (0.8 + 0.3 * blotch); h = 1.0 - seam; rough = 0.5;
        }
    } else if (creature == MANTA) {
        float back = smoothstep(-0.15, 0.25, at.normal.y);
        float cape = smoothstep(0.10, 0.02, abs(abs(l.x) - 0.42 - 0.25 * (l.z + 0.35)) - 0.09) * smoothstep(0.05, -0.25, l.z) * smoothstep(-0.62, -0.45, l.z);
        vec3 upper = mix(vec3(0.020, 0.024, 0.032) * (0.7 + 0.8 * blotch), vec3(0.42, 0.45, 0.48), 0.75 * cape);
        vec3 under = vec3(0.80, 0.82, 0.82) * (0.8 + 0.25 * blotch);
        under = mix(under, vec3(0.05), 0.9 * dots(vec3(l.x * 5.0, 0.5, l.z * 5.0), 0.25) + 0.8 * smoothstep(1.25, 1.6, abs(l.x)));
        c = part == 1.0 ? vec3(0.03) : mix(under, upper, back);
        h = noise(l * 160.0); deep = 0.002; rough = 0.45 + 0.2 * blotch;
    } else if (creature == STINGRAY) {
        float back = smoothstep(-0.1, 0.3, at.normal.y);
        c = mix(vec3(0.80, 0.78, 0.70), main_ * (0.65 + 0.7 * blotch), back);
        float spot = dots(vec3(l.x * 34.0, 0.5, l.z * 34.0), 0.34) * back;
        c = mix(c, mark, spot * (part == 1.0 ? 0.0 : 1.0));
        if (part == 1.0) c = mix(main_ * 0.5, mark, smoothstep(0.15, 0.05, abs(l.x)) * step(0.5, fract(u * 4.0)) * 0.8);
        h = tiny; deep = 0.0008; rough = 0.42; glow = 0.05 + 0.25 * spot;
    } else if (creature == SHARK) {
        float edge = l.y + 0.020 * sin(l.z * 9.0) + 0.030 * (blotch - 0.5);
        c = mix(vec3(0.78, 0.79, 0.76), vec3(0.24, 0.255, 0.26) * (0.75 + 0.5 * blotch), smoothstep(-0.035, 0.030, edge));
        if (part == 1.0) c = mix(vec3(0.25, 0.265, 0.27) * (0.8 + 0.4 * blotch), vec3(0.015), smoothstep(0.66, 0.78, u + 0.08 * (noise(l * 30.0) - 0.5)));
        else {
            float gill = 1.0;  // five slits, and the mouth
            for (int i = 0; i < 5; ++i) gill = min(gill, smoothstep(0.0015, 0.0055, abs(l.z + 0.455 - 0.026 * float(i) - 0.25 * l.y * l.y)) + smoothstep(0.045, 0.060, abs(l.y + 0.005)));
            c *= mix(0.25, 1.0, gill);
            float mouth = smoothstep(0.002, 0.007, abs(l.y + 0.030 + 0.25 * max(-0.70 - l.z, 0.0))) + smoothstep(-0.665, -0.655, l.z) + smoothstep(-0.76, -0.775, l.z);
            c *= mix(0.2, 1.0, clamp(mouth, 0.0, 1.0));
        }
        h = noise(l * 300.0); deep = 0.0010; rough = 0.48;
    } else if (creature == JELLYFISH) {
        float around = atan(l.x, l.z), facing = abs(dot(at.view, at.normal));
        c = mix(main_, mark, 0.5 + 0.5 * sin(around * 16.0));
        if (part == 0.0) {
            float rim = pow(1.0 - facing, 2.0);
            float inside = smoothstep(0.034, 0.024, abs(length(l.xz) - 0.055)) * step(0.0, l.y);  // four rings
            c = mix(c, vec3(1.0, 0.75, 0.9), 0.8 * inside);
            clear = clamp(0.16 + 0.60 * rim + 0.35 * inside + 0.35 * smoothstep(0.85, 1.0, u), 0.0, 0.92);
        } else clear = part == 1.0 ? 0.50 * (1.0 - 0.6 * u) : 0.62 * (1.0 - 0.5 * u);
        glow = 0.02; rough = 0.25; h = noise(l * 90.0);
    } else if (creature == MORAY) {
        float net = cells(l * vec3(26.0, 22.0, 26.0) + 0.6 * noise(l * 30.0), who);
        c = mix(mark, main_ * (0.7 + 0.7 * who), smoothstep(0.05, 0.22, net));
        if (part == 4.0 && at.normal.y > 0.4) c = vec3(0.75, 0.35, 0.32);
        h = noise(l * 120.0); deep = 0.0016; rough = 0.30 + 0.2 * blotch;
    } else if (creature == OCTOPUS) {
        // Its colors wander over it all the time
        float wave = clouds(l * 16.0 + vec3(0.0, at.time * 0.10, at.time * 0.06), 3), warts = noise(l * 130.0);
        c = mix(main_, mark, smoothstep(0.38, 0.66, wave));
        c *= 0.65 + 0.7 * warts;
        if (part == 2.0) c = vec3(0.85, 0.68, 0.60);
        h = warts; deep = 0.0042; rough = 0.55 - 0.25 * warts;
    } else if (creature == EELS) {
        c = mix(vec3(0.82, 0.78, 0.62), vec3(0.10, 0.08, 0.06), 0.85 * dots(l * vec3(120.0, 90.0, 120.0), 0.30));
        rough = 0.3; h = tiny; deep = 0.0003;
    } else if (creature == CUCUMBER) {
        float grain = noise(l * 140.0);
        c = part == 2.0 ? mark : main_ * (0.55 + 0.9 * blotch) * (0.75 + 0.5 * grain);
        h = grain; deep = 0.004; rough = 0.40 + 0.3 * grain;
    } else if (creature == SLUG) {
        c = part == 2.0 ? mix(main_, mark, smoothstep(0.70, 0.78, u) - smoothstep(0.90, 0.96, u)) : part == 1.0 ? mark : mix(main_, mark, smoothstep(0.35, 0.2, abs(fract(l.x * 160.0 + 0.4 * sin(l.z * 200.0)) - 0.5)) * 0.9);
        h = noise(l * 700.0); deep = 0.0003; rough = 0.18; glow = 0.12;
    }
    if (part == 3.0) {
        // A dark pupil with a thin colored ring. Eyes look to the side
        float ring = noise(l * 900.0);
        c = creature == CRAB || creature == SHRIMP || creature == EELS ? vec3(0.01) : mix(vec3(0.008), vec3(0.42, 0.30, 0.10) * (0.6 + 0.8 * ring), smoothstep(0.62, 0.80, 1.0 - abs(dot(normalize(at.normal), normalize(vec3(cos(radians(yaw)), 0.0, -sin(radians(yaw)))))) + 0.30));
        rough = 0.04; deep = 0.0; glow = 0.0;
    }
    // Bumps from how high the skin is on the screen, because it moves
    vec3 across = dFdx(at.position), up_ = dFdy(at.position);
    float wide = length(across) + length(up_), detail = 1.0 - smoothstep(0.6, 2.5, wide / (deep * size + 1e-6));
    vec3 r1 = cross(up_, f.normal), r2 = cross(f.normal, across);
    float area = dot(across, r1);
    f.normal = normalize(max(abs(area), 1e-12) * f.normal - sign(area) * (dFdx(h) * r1 + dFdy(h) * r2) * deep * size * detail);
    if (part != 3.0 && creature != JELLYFISH) c *= mix(1.0, 0.70 + 0.55 * h, 0.8);
    f.base_color.rgb = clamp(c, 0.0, 1.0);
    f.base_color.a = clear;
    f.roughness = clamp(rough, 0.04, 1.0);
    f.emissive = c * c * glow;
}
