// Plants in and at a lake. The whole part of V is 0 for leaves, 1 for stems, 2 for petals, and 3 for plumes, and U goes along them.
uniform float kind = 0.0;   // 0 pondweed, 1 ribbons, 2 reeds, 3 water lilies
uniform float sway = 0.05;  // meters that it moves to the sides for each meter of height, slowly as in water
uniform float pace = 0.7;
uniform float long_ = 0.0;  // ribbons and reeds: how much of a leaf near its end is brown

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    float up = max(position.y - at.middle.y, 0.0);
    float t = at.time * pace, a = at.middle.x * 0.7 + at.middle.z * 0.5;
    // A slow wave goes through all of them, and each part has a smaller one of its own
    vec2 way = vec2(sin(t + a + up * 0.9), 0.7 * cos(0.77 * t + a * 1.3 + up * 1.1));
    way += 0.35 * vec2(sin(2.3 * t + position.x * 5.0 + up * 3.0), cos(2.1 * t + position.z * 5.0 + up * 2.6));
    position.xz += way * sway * up;
    position.y -= 0.35 * sway * up * dot(way, way) * 0.5;
}

void surface(inout Surface s, Place at) {
    float part = floor(at.uv.y), u = at.uv.x, whose = random(floor(at.middle * 20.0));
    float own = fract(at.uv.y) / 0.9, patch_ = noise(at.position * 2.1), fine = noise(at.position * 60.0);
    vec3 c;
    s.roughness = 0.55;
    if (kind < 0.5) {
        c = mix(vec3(0.045, 0.085, 0.018), vec3(0.16, 0.20, 0.045), own);
        c = mix(c, vec3(0.15, 0.085, 0.03), 0.8 * smoothstep(0.60, 0.80, patch_ + 0.25 * (own - 0.5)));
        if (part > 0.5) c = vec3(0.12, 0.11, 0.04);
    } else if (kind < 1.5) {
        c = mix(vec3(0.030, 0.075, 0.016), vec3(0.11, 0.17, 0.035), 0.5 * own + 0.5 * u);
        c = mix(c, vec3(0.16, 0.10, 0.04), smoothstep(0.65, 1.0, u + 0.4 * (own - 0.5)));
    } else if (kind < 2.5) {
        c = mix(vec3(0.085, 0.135, 0.030), vec3(0.20, 0.24, 0.070), own);
        c = mix(c, vec3(0.36, 0.28, 0.13), smoothstep(0.72, 1.05, u + 0.5 * (own - 0.5)) + 0.9 * step(0.86, own));
        if (part > 0.5) c = mix(vec3(0.15, 0.17, 0.05), vec3(0.34, 0.27, 0.13), own);
        if (part > 2.5) c = mix(vec3(0.17, 0.10, 0.075), vec3(0.33, 0.23, 0.16), fine);
    } else {
        // Green above, and red below, with veins from the middle
        c = mix(vec3(0.040, 0.105, 0.022), vec3(0.095, 0.17, 0.035), own) * (0.85 + 0.3 * u);
        c = mix(c, vec3(0.20, 0.13, 0.035), smoothstep(0.70, 0.95, u * (0.6 + 0.6 * patch_)) * step(0.55, own));
        if (at.normal.y < 0.0) c = mix(vec3(0.16, 0.050, 0.035), vec3(0.11, 0.095, 0.030), own);
        s.roughness = 0.28;
        if (part > 0.5) { c = vec3(0.10, 0.075, 0.035); s.roughness = 0.6; }
        if (part > 1.5) { c = mix(vec3(0.72, 0.62, 0.62), vec3(0.86), smoothstep(0.0, 0.5, u)); s.roughness = 0.5; }
        if (part > 2.5) c = vec3(0.80, 0.52, 0.05);
    }
    // What lives on everything that stands in a lake
    c *= 0.72 + 0.35 * fine + 0.25 * patch_;
    s.base_color.rgb = c;
}
