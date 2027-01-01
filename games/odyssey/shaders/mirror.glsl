// The mirrors of the car. A real reflection would draw the whole forest once more, and there is always the same behind the
// car: the road, trees on both sides, and above them the sky, which is a real reflection.
uniform float way = 0.0;  // meters that the car has driven

void surface(inout Surface s, Place at) {
    vec3 r = reflect(-at.view, at.normal);
    float turn = atan(r.x, r.z), up = r.y / max(length(r.xz), 1e-3);
    float trees = 0.05 + 0.10 * noise(vec2(turn * 14.0 + way * 0.02, 1.0)) + 0.05 * noise(vec2(turn * 60.0 + way * 0.05, 5.0));
    float soft = max(fwidth(up), 0.004);
    float forest = 1.0 - smoothstep(trees - soft, trees + soft, up);
    float ground = 1.0 - smoothstep(-0.07, -0.05, up);
    vec3 color = mix(vec3(0.020, 0.035, 0.012) * (0.5 + noise(vec2(turn * 40.0 + way * 0.04, up * 50.0))), vec3(0.09, 0.09, 0.092), ground);
    s.base_color.rgb = mix(vec3(0.8), color, forest);
    s.metallic = 1.0 - forest;
    s.roughness = mix(0.04, 1.0, forest);
}
