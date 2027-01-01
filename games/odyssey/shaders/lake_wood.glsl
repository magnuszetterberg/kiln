// Old, grey wood at a lake, without any image. U of the mesh is the way of the grain: 0 along X, 1 along Y, and 2 along Z of Sculta,
// where Y is up, and each board has its own fraction of V. The whole part of V is 1 for round posts. Near the water it is dark,
// and below it, algae grow on it.
uniform float water = -99.0;  // height of the water in the world
uniform float paint_ = 0.0;   // how much old paint is left

void surface(inout Surface s, Place at) {
    float board = fract(at.uv.y) * 97.0, whole = floor(at.uv.y);
    vec3 p = at.local;
    // In the mesh, Sculta's Y is -Z
    vec3 along = whole > 0.5 || at.uv.x > 1.5 ? vec3(0, 1, 0) : at.uv.x > 0.5 ? vec3(1, 0, 0) : vec3(0, 0, 1);
    float way = dot(p, along);
    vec3 side = p - along * way;
    vec3 q = side * 62.0 + along * way * 2.2 + board;
    float grain = noise(q + 1.6 * noise(side * 9.0 + along * way * 1.3 + board)), fibers = noise(side * 260.0 + along * way * 7.0 + board);
    float cracks = smoothstep(0.66, 0.80, noise(side * 120.0 + along * way * 1.6 + board * 1.7));
    float spots = noise(p * 2.3 + board * 0.1);
    vec3 c = mix(vec3(0.105, 0.092, 0.078), vec3(0.33, 0.305, 0.27), 0.62 * grain + 0.38 * fibers);
    c *= 0.72 + 0.56 * random(vec2(floor(board * 7.0), 3.0));
    c = mix(c, c * vec3(1.20, 0.92, 0.66), 0.7 * random(vec2(floor(board * 7.0), 5.0)));
    s.roughness = 0.86 - 0.12 * grain;
    if (paint_ > 0.0) {
        float left_ = smoothstep(0.35, 0.50, paint_ * 0.8 + 0.5 * (noise(p * 7.0 + 3.0) - 0.5) + 0.35 * (grain - 0.5));
        c = mix(c, vec3(0.045, 0.085, 0.075) * (0.8 + 0.4 * spots), left_);
        s.roughness = mix(s.roughness, 0.55, left_);
    }
    c *= 1.0 - 0.72 * cracks;
    // Nails
    float above = at.position.y - water;
    float wet = 1.0 - smoothstep(0.02, 0.22, above + 0.10 * (spots - 0.5));
    c *= mix(1.0, 0.40, wet);
    s.roughness = mix(s.roughness, 0.35, wet * step(0.0, above));
    float algae = smoothstep(0.0, 0.35, -above + 0.15 * (spots - 0.5)) * smoothstep(0.20, 0.55, noise(p * 5.0) + 0.35);
    vec3 green = mix(vec3(0.018, 0.026, 0.006), vec3(0.085, 0.100, 0.022), noise(at.position * 70.0) * 0.7 + 0.3 * noise(at.position * 14.0));
    s.base_color.rgb = mix(c, green, algae);
    s.roughness = mix(s.roughness, 0.95, algae);
    vec3 slope;
    noise(q, slope);
    s.normal = normalize(s.normal - 0.10 * (slope - dot(slope, s.normal) * s.normal) * (1.0 - smoothstep(0.002, 0.02, length(fwidth(p)))));
}
