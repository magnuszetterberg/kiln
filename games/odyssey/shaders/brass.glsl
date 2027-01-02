// Old brass: bright where hands polish it, brown and a little green where nobody does, with fine scratches around its tubes.
uniform float around = 1.0;  // the scratches follow a tube along Y

void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    float wide = length(fwidth(p)), near_ = 1.0 - smoothstep(0.0004, 0.0016, wide);
    float large = noise(p * 16.0), middle = noise(p * 60.0 + 7.0), fine = noise(p * 330.0 + 3.0);
    float old = smoothstep(0.40, 0.72, 0.55 * large + 0.30 * middle + 0.15 * fine);
    vec3 slope;
    // Far longer around the tube than along it
    float line = noise(vec3(p.z * 2600.0, atan(p.x, p.y) * 5.0, 1.0), slope);
    float scratch = around * near_ * smoothstep(0.62, 0.90, line);
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.28, 0.145, 0.055), 0.70 * old);
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.13, 0.17, 0.11), 0.55 * smoothstep(0.66, 0.82, 0.6 * middle + 0.4 * large));
    s.roughness = clamp(s.roughness + 0.26 * old + 0.10 * (fine - 0.5) * near_ + 0.12 * scratch, 0.08, 1.0);
    // Fingers
    float print = smoothstep(0.55, 0.75, noise(p * 42.0 + 19.0)) * (0.5 + 0.5 * sin(1400.0 * length(p - floor(p * 42.0) / 42.0)));
    s.roughness += 0.10 * print * near_;
    s.metallic = mix(s.metallic, 0.75, old);
}
