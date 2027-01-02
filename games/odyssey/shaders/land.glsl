// The ground of the real land. Its photos repeat every few meters, which one sees from the air, so nothing has the same color for long
uniform float level = -999.0;  // height of the lake in the world

void surface(inout Surface s, Place at) {
    s.base_color.rgb /= vec3(1.15, 0.95, 1.75);  // what tools/drive.py adds for the light probes
    vec2 p = at.local.xz * mat2(0.8, 0.6, -0.6, 0.8);
    float large = noise(p / 61.0), middle = clouds(vec3(p / 17.0, 4.0), 3), small = noise(p / 2.3);
    float pixel = length(fwidth(p));
    vec3 tint = mix(vec3(0.72, 0.80, 0.74), vec3(1.10, 1.02, 0.86), smoothstep(0.25, 0.75, middle * 0.65 + large * 0.35));
    // Dry places, and dark ones with herbs
    tint *= mix(vec3(1.0), vec3(1.16, 1.00, 0.72), 0.7 * smoothstep(0.58, 0.72, noise(p / 29.0 + 40.0)));
    tint *= 0.88 + 0.24 * small;
    // From high above, one sees between the blades, where it is darker
    s.base_color.rgb *= tint * mix(1.0, 0.72, smoothstep(0.05, 0.8, pixel));
    float below = smoothstep(0.1, 0.9, level - at.position.y);
    if (below > 0.0 && length(at.position.xz - vec2(800.0, -40.0)) < 90.0) {
        // Mud that settled in the hollows, and algae on the stones
        float mud = smoothstep(0.35, 0.65, clouds(vec3(p / 1.9, 8.0), 4)), green = smoothstep(0.45, 0.70, clouds(vec3(p / 1.1, 21.0), 3));
        vec3 bed = mix(s.base_color.rgb * vec3(1.25, 1.10, 0.85), vec3(0.060, 0.050, 0.030) * (0.8 + 0.4 * small), 0.75 * mud);
        bed = mix(bed, vec3(0.045, 0.062, 0.016) * (0.6 + 0.8 * noise(p * 9.0)), 0.55 * green);
        s.base_color.rgb = mix(s.base_color.rgb, bed, below);
    }
}
