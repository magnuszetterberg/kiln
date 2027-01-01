// The floor of the passage, with a grate in the middle, and that of the room, which is soft
uniform float soft = 0.0;

void surface(inout Surface s, Place at) {
    vec2 p = at.position.xz;
    float pixel = length(fwidth(p)) * 0.8 + 0.0005, grain = clouds(vec3(p.x, 0.0, p.y) * 6.0, 3);
    if (soft > 0.5) {
        vec2 cell = floor(p / 1.1), near = 0.5 - abs(fract(p / 1.1) - 0.5);
        float gap = 1.0 - smoothstep(0.004, 0.006 + pixel, min(near.x, near.y) * 1.1);
        s.base_color.rgb = vec3(0.150, 0.155, 0.155) * (0.85 + 0.15 * random(cell)) * (0.85 + 0.3 * noise(p * 160.0) * (1.0 - smoothstep(0.002, 0.01, pixel))) * (1.0 - 0.6 * gap);
        s.roughness = 0.95;
        return;
    }
    float middle = 1.0 - smoothstep(0.72, 0.72 + pixel, abs(p.y));
    vec2 hole = abs(fract(p / vec2(0.10, 0.034)) - 0.5) * vec2(0.10, 0.034);
    float open_ = (1.0 - smoothstep(0.0, pixel, hole.x - 0.040)) * (1.0 - smoothstep(0.0, pixel, hole.y - 0.011));
    open_ = mix(open_, 0.52, smoothstep(0.004, 0.016, pixel)) * middle;
    float edge = 1.0 - smoothstep(0.02, 0.02 + pixel, abs(abs(p.y) - 0.74));
    float plate = 1.0 - smoothstep(0.004, 0.006 + pixel, (0.5 - abs(fract(p.x / 1.69 + 0.33) - 0.5)) * 1.69);
    vec3 color = mix(vec3(0.17, 0.172, 0.175), vec3(0.12, 0.122, 0.125), middle) * (0.8 + 0.4 * grain);
    s.base_color.rgb = mix(color * (1.0 - 0.94 * open_), vec3(0.52, 0.22, 0.02), edge * 0.8) * (1.0 - 0.7 * plate);
    s.metallic = 0.6 * (1.0 - open_);
    s.roughness = 0.42 + 0.25 * grain;
}
