// The floor of the hangar: concrete with the marks where the ship lands, and gray dust from outside
float band(float x, float half_, float pixel) { return 1.0 - smoothstep(half_, half_ + pixel, abs(x)); }

void surface(inout Surface s, Place at) {
    vec2 p = at.position.xz;
    float pixel = length(fwidth(p)) * 0.8 + 0.001;
    float worn = smoothstep(0.30, 0.52, clouds(vec3(p.x, 0.0, p.y) * 2.2, 4) + 0.12 * (noise(p * 19.0) - 0.5));
    vec3 color = s.base_color.rgb * 0.75;
    float r = length(p);
    // A ring, a cross, and the way to the door on the left
    float white = band(r - 6.2, 0.12, pixel) + band(r - 5.75, 0.035, pixel);
    white += (band(p.x, 0.05, pixel) + band(p.y, 0.05, pixel)) * step(r, 1.6) * step(0.25, r);
    float yellow = (band(abs(p.y) - 1.45, 0.06, pixel)) * step(p.x, -6.5) * step(-11.9, p.x);
    yellow += band(abs(p.x) - 8.8, 0.07, pixel) * step(6.4, abs(p.y)) * step(0.3, fract(p.y / 1.2));
    color = mix(color, vec3(0.55), clamp(white, 0.0, 1.0) * worn);
    color = mix(color, vec3(0.50, 0.25, 0.015), clamp(yellow, 0.0, 1.0) * worn);
    // Stripes of danger at the edge to the outside
    float stripes = step(14.9, p.y) * step(p.y, 15.7);
    color = mix(color, mix(vec3(0.02), vec3(0.50, 0.25, 0.015), step(0.5, fract((p.x + p.y) / 0.9))), stripes * worn);
    // What the engines blew in, and where they burned the floor
    float dust = smoothstep(4.0, 16.0, p.y) * 0.55 * clouds(vec3(p.x * 0.5, 3.0, p.y * 0.25), 4) + 0.25 * smoothstep(0.55, 0.8, clouds(vec3(p.x, 9.0, p.y) * 0.45, 4));
    color = mix(color, vec3(0.135, 0.13, 0.125), dust);
    float burned = exp(-dot(p - vec2(0.0, 0.2), p - vec2(0.0, 0.2)) / 9.0) * (0.5 + 0.5 * noise(p * 1.7));
    s.base_color.rgb = color * (1.0 - 0.55 * burned);
    s.roughness = clamp(s.roughness * 0.75 + dust * 0.5, 0.0, 1.0);
}
