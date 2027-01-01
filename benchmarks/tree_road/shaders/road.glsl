// Asphalt with lines that are worn, dark tracks of wheels, and edges that crumble. u is meters across, and v along the road.
void surface(inout Surface s, Place at) {
    float across = at.uv.x, along = at.uv.y, wide = max(fwidth(across), 0.002);
    float patches = noise(vec2(across * 1.3, along * 0.35)), fine = noise(vec2(across, along) * 9.0);
    s.base_color.rgb *= 0.72 + 0.45 * patches;
    float tracks = exp(-pow((abs(abs(across) - 1.65) - 0.75) / 0.34, 2.0));
    s.base_color.rgb *= 1.0 - 0.20 * tracks;
    s.roughness *= 1.0 - 0.15 * tracks;
    float edge = 1.0 - smoothstep(0.05 - wide, 0.05 + wide, abs(abs(across) - 3.0));
    float dashes = (1.0 - smoothstep(0.05 - wide, 0.05 + wide, abs(across))) * step(fract(along / 12.0), 0.25);
    float worn = smoothstep(0.28, 0.55, 0.6 * fine + 0.5 * patches);
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.62, 0.61, 0.57), max(edge, dashes) * worn * 0.85);
    float crumbs = smoothstep(3.12, 3.34, abs(across) + 0.3 * (noise(vec2(along * 2.3, across * 2.0)) - 0.5));
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.16, 0.14, 0.11) * (0.6 + 0.8 * fine), crumbs);
}
