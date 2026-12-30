// Corals, sponges, and everything else that grows. U is how far along its shape a place is, and V its kind plus a random
// share, see tools/kit.py. Every copy gets a slightly different color.
uniform float look = 0.0;   // 0 small polyps, 1 the valleys of a brain coral, 2 pores of a sponge, 3 smooth, 4 clear bubbles
uniform float red = 0.6;
uniform float green = 0.3;
uniform float blue = 0.2;
uniform float tip_red = 1.0;
uniform float tip_green = 0.9;
uniform float tip_blue = 0.8;
uniform float fine = 60.0;  // details for each meter
uniform float deep = 0.5;   // how much they stand out
uniform float vary = 0.5;   // how different the colors of copies are
uniform float glow = 0.06;  // many corals turn blue light into light of their own color
uniform float sway = 0.0;   // meters that the end of a shape moves with the current

float cells(vec3 p) {
    vec3 cell = floor(p - 0.5);
    float best = 9.0;
    for (int i = 0; i < 8; ++i) {
        vec3 c = cell + vec3(i & 1, (i >> 1) & 1, i >> 2);
        vec3 at = c + 0.25 + 0.5 * vec3(random(c), random(c + 31.7), random(c + 77.1));
        vec3 gap = at - p;
        best = min(best, dot(gap, gap));
    }
    return sqrt(best);
}

float valleys(vec3 p) {
    float warp = noise(p * 0.35) * 5.0;
    return abs(sin(3.2 * (noise(p * 0.8 + warp) + 0.5 * noise(p * 1.7 + 9.0)) * 3.0));
}

float height(vec3 p) {
    if (look < 0.5) return 1.0 - smoothstep(0.05, 0.55, cells(p * fine));
    if (look < 1.5) return smoothstep(0.05, 0.75, valleys(p * fine));
    if (look < 2.5) return 0.6 * smoothstep(0.10, 0.45, cells(p * fine)) + 0.4 * noise(p * fine * 0.5);
    return noise(p * fine);
}

vec3 turn_hue(vec3 color, float angle) {
    const vec3 axis = vec3(0.57735);
    return max(color * cos(angle) + cross(axis, color) * sin(angle) + axis * dot(axis, color) * (1.0 - cos(angle)), 0.0);
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    if (sway <= 0.0) return;
    // The current goes back and forth, as waves pass above.
    float t = at.time * 0.9 + dot(at.middle.xz, vec2(0.21, 0.17));
    float bend = at.uv.x * at.uv.x;
    float gust = 0.6 + 0.4 * sin(at.time * 0.23 + at.middle.x * 0.1);
    vec2 push = vec2(sin(t), 0.55 * sin(t * 0.83 + 1.3)) + 0.25 * vec2(sin(2.7 * t + 5.0 * at.uv.x + 6.0 * fract(at.uv.y)), cos(2.3 * t + 6.0 * fract(at.uv.y)));
    position.xz += sway * bend * gust * push;
    position.y -= sway * 0.35 * bend * gust * dot(push, push) * 0.5;
}

void surface(inout Surface s, Place at) {
    vec3 p = at.position - at.middle;
    float part = fract(at.uv.y) / 0.9;
    float kind = floor(at.uv.y);
    float copy = random(floor(at.middle * 50.0));
    float away = distance(at.position, at.position + at.view) + length(fwidth(p)) * 400.0;

    vec3 base = turn_hue(vec3(red, green, blue), (copy - 0.5) * vary * 1.4) * mix(0.75, 1.25, random(floor(at.middle * 50.0) + 3.0));
    vec3 tip = vec3(tip_red, tip_green, tip_blue);
    base *= mix(0.85, 1.15, part);

    float detail = 1.0 - smoothstep(3.0, 9.0, length(fwidth(p)) * fine * 6.0);
    float h = 0.5;
    if (detail > 0.01) {
        float e = 0.12 / fine;
        h = height(p);
        vec3 change = vec3(height(p + vec3(e, 0, 0)), height(p + vec3(0, e, 0)), height(p + vec3(0, 0, e))) - h;
        change -= dot(change, s.normal) * s.normal;
        s.normal = normalize(s.normal - change * deep * 1.6 * detail);
        h = mix(0.5, h, detail);
    }
    // Lumps and scars of many years, larger than the polyps, and grain that is finer
    float coarse = fine * 0.17, near_ = 1.0 - smoothstep(3.0, 9.0, length(fwidth(p)) * coarse * 6.0);
    float worn = noise(p * coarse + copy * 30.0);
    if (near_ > 0.01) {
        vec3 q = p * coarse + copy * 30.0;
        vec3 change = vec3(noise(q + vec3(0.15, 0, 0)), noise(q + vec3(0, 0.15, 0)), noise(q + vec3(0, 0, 0.15))) - worn;
        change -= dot(change, s.normal) * s.normal;
        s.normal = normalize(s.normal - change * 1.3 * near_);
    }
    float grain = noise(p * fine * 4.0) - 0.5;
    float grain_near = 1.0 - smoothstep(0.1, 0.4, length(fwidth(p)) * fine * 4.0);

    float end = smoothstep(0.55, 1.0, at.uv.x);
    if (kind >= 2.0) end = 0.85;  // polyps
    vec3 color = mix(base, tip, end * 0.9);
    if (look < 0.5) color = mix(color * 0.72, mix(color, tip, 0.35), h);
    else if (look < 1.5) color = mix(tip * 0.8, base, smoothstep(0.25, 0.7, h));
    else if (look < 2.5) color *= 0.55 + 0.7 * h;
    else color *= 0.8 + 0.4 * h;
    // Old growth and shade between branches
    color *= mix(0.45, 1.0, smoothstep(-0.05, 0.35, at.uv.x + (kind >= 1.0 ? 1.0 : 0.25)));
    color *= 0.85 + 0.3 * noise(at.position * 1.7);

    s.base_color.rgb = clamp(color, 0.0, 1.0);
    // Living tissue is slimy on top of the polyps, and the pits between them and old scars are dull
    float rough = look > 3.5 ? 0.12 + 0.12 * worn : look > 2.5 ? 0.50 : mix(0.82, 0.38, h);
    s.roughness = clamp(rough + 0.30 * (worn - 0.5) + 0.25 * grain * grain_near - 0.10 * end, 0.10, 0.95);
    s.base_color.rgb *= (1.0 + 0.25 * grain * grain_near) * mix(0.80, 1.12, worn);
    float rim = pow(1.0 - clamp(dot(at.view, at.normal), 0.0, 1.0), 2.0);
    s.emissive = color * color * glow * (1.0 + 1.5 * rim + 1.5 * end);
}
