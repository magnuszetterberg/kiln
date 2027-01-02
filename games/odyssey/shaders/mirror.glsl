// The mirrors of the car. A real reflection would draw the whole forest once more, and there is always the same behind the
// car: the road, trees on both sides, and above them the sky, which is a real reflection.
uniform float way = 0.0;     // meters that the car has driven
uniform float aside = 0.0;   // where somebody has turned the glass to, for the eyes of the driver. The housing stays as it is
uniform float lift = 0.0;
uniform float inside = 0.0;  // 1: the seats and the rear window are in front of all that

void surface(inout Surface s, Place at) {
    // Round corners. The sides of the plate are as wide as they are in the scene
    vec2 half_ = 0.5 * (inside > 0.5 ? vec2(0.224, 0.050) : vec2(0.128, 0.076)), corner = abs(at.local.xy) * 2.0 * half_ - half_ + 0.018;
    s.base_color.a = step(length(max(corner, 0.0)), 0.018);
    vec3 across = normalize(cross(vec3(0.0, 1.0, 0.0), at.normal));
    vec3 glass = normalize(at.normal + across * aside + vec3(0.0, lift, 0.0));
    vec3 r = reflect(-at.view, glass);
    // As seen from the car, which looks along -at.normal
    float turn = atan(dot(r, across), dot(r, at.normal)), up = r.y / max(length(r.xz), 1e-3);
    float soft = max(fwidth(up), 0.003);
    float trees = 0.03 + 0.26 * smoothstep(0.02, 0.5, abs(turn)) + 0.05 * noise(vec2(turn * 24.0 + way * 0.02, 1.0)) + 0.03 * noise(vec2(turn * 90.0 + way * 0.05, 5.0));
    float forest = 1.0 - smoothstep(trees - soft, trees + soft, up);
    // The ground is a little more than a meter below
    float ground = 1.0 - smoothstep(-0.012, -0.004, up);
    float away = 1.15 / max(-up, 0.004), x = turn * away;
    vec3 grass = vec3(0.075, 0.090, 0.030) * (0.6 + 0.8 * noise(vec2(x * 0.6, (away + way) * 0.10)));
    vec3 road = vec3(0.10, 0.10, 0.102) * (0.9 + 0.2 * noise(vec2(x * 1.5, (away - way) * 0.2)));
    float line = smoothstep(0.10 + 0.002 * away, 0.05, abs(x + 1.65)) * step(fract((away - way) / 12.0), 0.25);
    road = mix(road, vec3(0.5), max(line, smoothstep(0.09 + 0.002 * away, 0.05, abs(abs(x + 1.65) - 3.0))) * 0.8);
    float on_road = 1.0 - smoothstep(3.2, 3.5, abs(x + 1.65));
    vec3 leaves = vec3(0.022, 0.034, 0.014) * (0.4 + 1.1 * noise(vec2(turn * 60.0 + way * 0.04, up * 60.0)));
    vec3 color = mix(leaves, mix(grass, road, on_road), ground);
    float shown = 1.0 - forest;
    if (inside > 0.5) {
        vec2 q = abs(vec2(turn, up + 0.02)) - vec2(0.34, 0.085);
        float frame_ = smoothstep(-0.004, 0.004, length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.03);
        vec2 head = abs(vec2(abs(turn - 0.02) - 0.21, up + 0.16)) - vec2(0.045, 0.05);
        float seats = 1.0 - smoothstep(-0.004, 0.004, length(max(head, 0.0)) + min(max(head.x, head.y), 0.0) - 0.025);
        float dark = max(frame_, seats);
        color = mix(color, vec3(0.030, 0.026, 0.022) * (1.0 + seats), dark);
        shown *= 1.0 - dark;
    }
    s.base_color.rgb = mix(color, vec3(0.8), shown);
    s.metallic = shown;
    s.roughness = mix(1.0, 0.04, shown);
    s.normal = normalize(mix(at.normal, glass, shown));
}
