// Flames on a few upright sheets: noise that rises, thinner toward the top. u goes up, and v from side to side.
uniform float speed = 1.0;

void surface(inout Surface s, Place at) {
    float up = at.uv.x, side = at.uv.y * 2.0 - 1.0;
    float t = at.time * speed + dot(at.normal, vec3(7.0, 0.0, 3.0));
    vec3 p = vec3(at.position.x + at.position.z, at.position.y, at.position.x - at.position.z);
    float sway = (noise(vec3(p.y * 3.0 - t * 2.2, t * 0.7, 2.0)) - 0.5) * 0.9 * up;
    float lick = 0.6 * noise(vec3(p.xz * 9.0, p.y * 4.5 - t * 3.4)) + 0.4 * noise(vec3(p.xz * 21.0, p.y * 10.0 - t * 5.2));
    float body = 1.0 - abs(side + sway) * (1.15 + 1.5 * up) - up * 0.85;
    float heat = body + 1.25 * (lick - 0.52);
    heat *= smoothstep(0.0, 0.10, up) * smoothstep(1.0, 0.85, abs(side)) * smoothstep(1.0, 0.8, up);
    float shape = smoothstep(0.06, 0.42, heat);
    // From the edge of the sheet, it would be a bright line
    shape *= smoothstep(0.10, 0.45, abs(dot(at.normal, at.view)));
    s.base_color = vec4(0.0, 0.0, 0.0, 0.55 * shape);
    s.emissive = mix(vec3(1.0, 0.13, 0.008), vec3(1.0, 0.50, 0.12), smoothstep(0.15, 0.75, heat)) * (0.8 + 5.0 * heat * heat) * 2.2;
    s.roughness = 1.0;
}
