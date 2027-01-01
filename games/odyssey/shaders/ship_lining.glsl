// The cabin: a floor with plates that do not slip, walls with seams, and a dark frame around the front window
void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    vec3 flat_ = abs(normalize(cross(dFdx(p), dFdy(p)) + vec3(1e-9)));
    float pixel = length(fwidth(p)) + 0.0005;
    float grain = clouds(p * 9.0, 3);
    if (flat_.y > 0.9 && p.y < 1.3) {
        vec2 on = p.xz, cell = fract(vec2(on.x + on.y, on.x - on.y) / 0.075) - 0.5;
        float turn = mod(floor((on.x + on.y) / 0.075) + floor((on.x - on.y) / 0.075), 2.0);
        vec2 way = turn > 0.5 ? cell : cell.yx;
        float knob = (1.0 - smoothstep(0.0, 0.06, max(abs(way.x) - 0.34, abs(way.y) - 0.07))) * (1.0 - smoothstep(0.006, 0.02, pixel));
        vec2 near = (0.5 - abs(fract((on + vec2(0.45, 0.2)) / vec2(0.9, 1.0)) - 0.5)) * vec2(0.9, 1.0);
        float gap = 1.0 - smoothstep(0.004, 0.006 + pixel, min(near.x, near.y));
        // Where people walk, it is polished
        float walked = exp(-pow(on.x / 0.55, 2.0)) * smoothstep(-1.2, 0.0, on.y) + exp(-pow((on.y - 0.7) / 0.5, 2.0)) * step(on.x, 0.0);
        s.base_color.rgb = vec3(0.060, 0.062, 0.066) * (0.75 + 0.5 * grain) * (1.0 + 0.7 * knob) * (1.0 - 0.8 * gap) * (1.0 + 0.5 * walked);
        s.roughness = 0.62 - 0.18 * knob - 0.12 * walked;
        s.metallic = 0.5;
        return;
    }
    float side = flat_.x > flat_.z ? p.z : p.x;
    vec2 near = (0.5 - abs(fract(vec2(side, p.y - 1.1) / vec2(0.95, 0.66)) - 0.5)) * vec2(0.95, 0.66);
    float ring = 0.5 - abs(fract(p.z / 0.95) - 0.5);
    float gap = flat_.y > 0.6 ? 1.0 - smoothstep(0.004, 0.006 + pixel, ring * 0.95) : 1.0 - smoothstep(0.004, 0.006 + pixel, min(near.x, near.y));
    vec3 color = vec3(0.36, 0.355, 0.335) * (0.92 + 0.14 * grain);
    // Around the front it is black, so that nothing shines in the window
    color = mix(color, vec3(0.014), 1.0 - smoothstep(-1.92, -1.90, p.z));
    s.base_color.rgb = color * (1.0 - 0.75 * gap);
    s.roughness = 0.85;
}
