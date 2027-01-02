// What eighty years do to a house. The photos and drawings of games/house are clean and the same everywhere, so this adds what
// one sees up close: grain and cracks in wood, pits in bricks, runs of dirt below edges, algae where it stays wet, and soot.
// Lengths are in meters
uniform float wood = 0.0;     // paint on wood
uniform float upright = 0.0;  // 1: the grain goes up, as in posts. 0: to the side, as in the boards of the walls
uniform float bare = 0.0;     // wood whose paint is gone: gray, where the picture has a bright brown
uniform float bricks = 0.0;
uniform float soot_x = 0.0;   // the middle of a fireplace
uniform float soot_y = -99.0; // the top of its opening
uniform float burnt = 0.0;
uniform float wet = 0.0;      // how high algae climb from the ground

// The normal of a surface with this height on it
vec3 raised(vec3 n, vec3 p, float h) {
    vec3 dx = dFdx(p), dy = dFdy(p), a = cross(dy, n), b = cross(n, dx);
    float d = dot(dx, a);
    vec3 slope = sign(d) * (dFdx(h) * a + dFdy(h) * b);
    return normalize(abs(d) * n - slope + n * 1e-12);
}

void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    float pixel = length(fwidth(p));
    float near_ = 1.0 - smoothstep(0.0012, 0.006, pixel);  // where the finest things are larger than a pixel
    vec3 c = s.base_color.rgb;
    float large = noise(p * 1.3 + 7.0), middle = clouds(p * 5.0, 3), high = 0.0;
    if (wood > 0.0) {
        float side = p.x + p.z;
        vec3 q = upright > 0.5 ? vec3(p.x * 190.0, p.y * 5.0, p.z * 190.0) : vec3(side * 5.0, p.y * 190.0, 3.0);
        vec3 wide = upright > 0.5 ? vec3(p.x * 42.0, p.y * 1.7, p.z * 42.0) : vec3(side * 1.7, p.y * 42.0, 9.0);
        float grain = noise(q), bands = noise(wide);
        // Old paint keeps the grain below it, and cracks along it
        float crack = smoothstep(0.66, 0.78, 0.55 * grain + 0.45 * bands + 0.12 * (middle - 0.5)) * near_;
        high = near_ * (0.0007 * grain + 0.0011 * bands - 0.0012 * crack);
        c *= mix(1.0, 0.80 + 0.30 * bands + 0.10 * grain, wood);
        c = mix(c, vec3(0.085, 0.078, 0.068), 0.65 * crack * wood);
        // Rain takes dust down in runs, which are long and thin
        float runs = smoothstep(0.42, 0.78, 0.45 * noise(vec3(side * 9.0, p.y * 0.5, 4.0)) + 0.55 * noise(vec3(side * 46.0, p.y * 1.1, 17.0))) * (0.4 + 0.6 * large);
        c *= mix(vec3(1.0), vec3(0.62, 0.58, 0.50), 0.62 * runs * wood);
        c *= mix(vec3(1.0), vec3(0.95, 0.90, 0.78), smoothstep(0.35, 0.75, middle) * 0.8 * wood);  // yellow with age
        s.roughness = mix(s.roughness, 0.92, 0.5 * wood);
        s.metallic = 0.0;
    }
    if (bare > 0.0) {
        float light = dot(c, vec3(0.3, 0.6, 0.1)), brown = smoothstep(0.25, 0.60, (c.r - c.b) / max(c.r, 0.01));
        vec3 gray = mix(vec3(0.085, 0.072, 0.058), vec3(0.27, 0.235, 0.195), clamp(light * 3.2, 0.0, 1.0)) * (0.75 + 0.5 * middle);
        c = mix(c, gray, bare * brown);
    }
    if (bricks > 0.0) {
        float is = smoothstep(0.30, 0.55, (c.r - c.b) / max(c.r, 0.01));
        float pits = noise(p * 260.0), sand = noise(p * 90.0), blot = clouds(p * 23.0, 3);
        // Fired clay is brown and orange and never one color
        vec3 clay = mix(vec3(0.60, 0.86, 1.00), vec3(0.74, 1.25, 1.35), noise(p * vec3(4.3, 13.0, 4.3)));
        c = mix(c * vec3(0.86, 0.82, 0.74), c * clay, is) * (0.62 + 0.55 * blot + 0.18 * sand);
        c = mix(c, vec3(0.36, 0.33, 0.29), 0.16 * smoothstep(0.40, 0.85, clouds(p * 15.0 + 3.0, 4)) * (1.0 - is * 0.5));  // lime comes out of old walls
        c *= 1.0 - 0.45 * near_ * smoothstep(0.66, 0.80, pits);
        high = near_ * (0.0013 * sand + 0.0007 * pits) + 0.0016 * blot;
        float up = p.y - soot_y, off = abs(p.x - soot_x);
        float black = smoothstep(0.48, 0.0, up + 0.45 * off + 0.30 * (blot - 0.5)) * smoothstep(-0.30, 0.02, up) * step(-50.0, soot_y);
        c = mix(c, vec3(0.018, 0.016, 0.015), 0.88 * black);
        s.roughness = 0.95;
        s.metallic = 0.0;
    }
    if (burnt > 0.0) {
        float char_ = smoothstep(0.30, 0.62, clouds(p * 14.0, 3) + 0.15);
        c = mix(c * vec3(0.50, 0.44, 0.38), vec3(0.016, 0.014, 0.013), char_ * burnt);
        s.roughness = mix(s.roughness, 0.95, burnt);
    }
    if (wet > 0.0) {
        float low = smoothstep(wet, -0.15, p.y + 0.55 * (middle - 0.5) + 0.3 * (large - 0.5));
        c = mix(c, vec3(0.050, 0.062, 0.026) * (0.7 + 0.6 * middle), 0.72 * low);
        s.roughness = mix(s.roughness, 1.0, low);
    }
    s.base_color.rgb = c;
    s.normal = raised(s.normal, at.position, high);
}
