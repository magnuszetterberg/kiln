// An anemone. Its arms spread and drift with the current. Now and then, one has caught something: it curls in to the mouth,
// and opens again. When something large comes close, all of them pull in. U is how far along an arm a place is.
uniform float red = 0.4;
uniform float green = 0.3;
uniform float blue = 0.1;
uniform float tip_red = 0.9;
uniform float tip_green = 0.4;
uniform float tip_blue = 0.8;
uniform float open = 1.0;   // 0 is closed. scripts/anemone.lua changes it
uniform float size = 1.0;

float hold(float own, float time) {
    // Each arm eats at times of its own: in quickly, a moment at the mouth, and slowly out
    float turn = fract(time * (0.045 + 0.03 * fract(own * 5.3)) + own * 17.0);
    return smoothstep(0.0, 0.05, turn) * (1.0 - smoothstep(0.13, 0.28, turn)) * step(0.35, fract(own * 9.7));
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    float kind = floor(at.uv.y);
    float own = fract(at.uv.y) / 0.9;
    float u = at.uv.x;
    vec3 p = (position - at.middle) / size;
    vec3 mouth = vec3(0.0, 0.17, 0.0);
    float shut = 1.0 - open;
    if (kind < 0.5) {  // the foot gets shorter and thicker
        p.xz *= 1.0 - 0.12 * shut;
        p.y *= 1.0 - 0.25 * shut;
    } else {
        // The current, as a wave that runs over all arms, and a slow reaching of each one
        float t = at.time * 0.8 + dot(at.middle.xz, vec2(0.21, 0.17));
        vec2 flow = vec2(sin(t - p.x * 3.0), 0.7 * sin(0.8 * t + 1.3 - p.z * 3.0));
        float bend = u * u;
        p.xz += 0.055 * bend * flow * open;
        p += 0.030 * bend * open * vec3(sin(at.time * 0.9 + own * 50.0 + 3.0 * u), 0.8 * sin(at.time * 0.7 + own * 91.0), cos(at.time * 1.1 + own * 73.0 + 3.0 * u));
        p.y += 0.02 * u * open * sin(at.time * 0.35);
        float eats = hold(own, at.time) * open;
        // Curling in: the tip goes up and over to the mouth
        vec3 target = mouth + vec3(0.0, 0.03 + 0.10 * sin(3.14159 * u), 0.0) + 0.015 * vec3(sin(own * 60.0), 0.0, cos(own * 60.0));
        p = mix(p, target, eats * smoothstep(0.15, 1.0, u) * 0.92);
        // Closing: short arms, all pulled to the middle
        vec3 small = vec3(p.x * 0.42, 0.10 + 0.05 * u + 0.10 * (1.0 - length(p.xz)) * u, p.z * 0.42);
        p = mix(p, small, smoothstep(0.0, 1.0, clamp(shut * 1.25 - 0.25 * own, 0.0, 1.0)));
    }
    position = at.middle + p * size;
}

// Skin: warts on the foot, and fine rings with small knobs of stinging cells on the arms
float skin(vec3 p, float u, float kind) {
    if (kind < 0.5) return 0.6 * smoothstep(0.35, 0.75, noise(p * 34.0)) + 0.4 * noise(p * 90.0);
    return 0.45 * (0.5 + 0.5 * sin(u * 150.0 + 3.0 * noise(p * 30.0))) + 0.55 * noise(p * 120.0);
}

void surface(inout Surface s, Place at) {
    float kind = floor(at.uv.y);
    float own = fract(at.uv.y) / 0.9;
    float u = at.uv.x;
    vec3 base = vec3(red, green, blue), tip = vec3(tip_red, tip_green, tip_blue);
    vec3 c = kind < 0.5 ? mix(base * 1.1, vec3(0.75, 0.25, 0.20), 0.45 + 0.3 * noise(at.local * 26.0)) : mix(base * (0.55 + 0.5 * u), tip, smoothstep(0.80, 0.95, u));
    c *= 0.85 + 0.3 * own;
    // Something small and bright sticks to an arm that eats
    s.base_color.rgb = c;
    float wide = length(fwidth(at.local)), detail = 1.0 - smoothstep(0.004, 0.016, wide);
    float h = 0.5;
    if (detail > 0.01) {
        // From how the skin changes on the screen, because the arms move
        h = mix(0.5, skin(at.local, u, kind), detail);
        vec3 across = dFdx(at.position), up_ = dFdy(at.position);
        vec3 r1 = cross(up_, s.normal), r2 = cross(s.normal, across);
        float area = dot(across, r1);
        vec3 slope = sign(area) * (dFdx(h) * r1 + dFdy(h) * r2) * 0.0022 * size;
        s.normal = normalize(max(abs(area), 1e-12) * s.normal - slope);
        s.base_color.rgb *= 0.70 + 0.6 * h;
    }
    s.roughness = clamp((kind < 0.5 ? 0.60 : 0.42) - 0.28 * (h - 0.5) - 0.14 * smoothstep(0.80, 0.95, u) * kind, 0.12, 0.9);
    float rim = pow(1.0 - clamp(dot(at.view, at.normal), 0.0, 1.0), 2.0);
    s.emissive = c * (0.10 + 0.35 * rim * u + 0.30 * smoothstep(0.80, 0.95, u) * kind);
}
