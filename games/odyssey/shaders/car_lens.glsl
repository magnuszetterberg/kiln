// Lamps behind colored plastic: prisms in rows, and a mirror behind them that is brighter in the middle
uniform float rows = 90.0;  // prisms in a meter

void surface(inout Surface s, Place at) {
    vec2 q = fract(at.local.xy * rows) - 0.5;
    float seen = 1.0 - smoothstep(0.15, 0.6, length(fwidth(at.local.xy * rows)));
    float prism = 1.0 - 2.0 * max(abs(q.x), abs(q.y));
    vec2 part = fract(at.local.xy * 9.0) - 0.5;
    s.base_color.rgb *= mix(0.75, 0.35 + 0.9 * prism, seen) * (1.25 - 1.3 * dot(part, part));
    s.normal = normalize(s.normal + seen * 0.35 * vec3(q, 0.0));
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.12, 0.10, 0.07), 0.25 * noise(at.local * 23.0));
}
