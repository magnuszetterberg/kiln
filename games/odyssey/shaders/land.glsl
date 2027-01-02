// The ground of the real land. Its photos repeat every few meters, which one sees from the air, so nothing has the same color for long
void surface(inout Surface s, Place at) {
    vec2 p = at.local.xz * mat2(0.8, 0.6, -0.6, 0.8);
    float large = noise(p / 61.0), middle = clouds(vec3(p / 17.0, 4.0), 3), small = noise(p / 2.3);
    float pixel = length(fwidth(p));
    vec3 tint = mix(vec3(0.72, 0.80, 0.74), vec3(1.10, 1.02, 0.86), smoothstep(0.25, 0.75, middle * 0.65 + large * 0.35));
    // Dry places, and dark ones with herbs
    tint *= mix(vec3(1.0), vec3(1.16, 1.00, 0.72), 0.7 * smoothstep(0.58, 0.72, noise(p / 29.0 + 40.0)));
    tint *= 0.88 + 0.24 * small;
    // From high above, one sees between the blades, where it is darker
    s.base_color.rgb *= tint * mix(1.0, 0.72, smoothstep(0.05, 0.8, pixel));
}
