// What keeps the air in the hangar. It is only seen near its edges, and where the ship goes through
uniform float hit = 0.0;   // 0 to 1

void surface(inout Surface s, Place at) {
    vec2 p = at.position.xy;
    float edge = min(min(12.0 - abs(p.x), 9.0 - p.y), p.y + 0.6);
    vec2 q = p / vec2(0.52, 0.90), a = mod(q, 1.0) - 0.5, b = mod(q + 0.5, 1.0) - 0.5;
    vec2 near = dot(a, a) < dot(b, b) ? a : b;
    near = abs(near * vec2(0.52, 0.90));
    float cell = 0.26 - max(near.x, near.x * 0.5 + near.y * 0.866);
    float lines = 1.0 - smoothstep(0.006, 0.012 + length(fwidth(p)), cell);
    float r = length(p - vec2(0.0, 2.3)), wave = exp(-pow((r - 1.0 - 9.0 * hit) / 1.1, 2.0)) * step(0.001, hit) * (1.0 - hit);
    float glow = exp(-edge * 1.9) * (0.45 + 0.25 * noise(vec3(p * 1.5, at.time * 0.8))) + wave * 0.9;
    float power = glow * (0.45 + 1.2 * lines) + 0.004;
    s.base_color = vec4(0.0, 0.0, 0.0, clamp(power * 0.5, 0.0, 0.6));
    s.emissive = vec3(0.25, 0.68, 1.0) * 1.6;
    s.metallic = 1.0;
    s.roughness = 1.0;
}
