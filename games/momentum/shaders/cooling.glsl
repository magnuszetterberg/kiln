// Metal that has just left the kiln: it glows, and cools down from its edges and in spots.

uniform float heat = 0.0;  // 1 is almost white, 0 is cold

void surface(inout Surface surface, Place at) {
    const float spots = clouds(at.local * 3.0 + vec3(0, at.time * 0.05, 0), 4) - 0.5;
    const float edge = pow(1.0 - abs(dot(at.normal, at.view)), 2.0);
    const float warm = clamp(heat * 1.25 + (spots * 1.1 - edge * 0.25) * min(heat * 3.0, 1.0) * (1.2 - heat), 0.0, 1.3);
    // Red comes first and leaves last, as with everything that glows
    surface.emissive += vec3(14.0 * pow(warm, 1.8), 5.0 * pow(warm, 2.6), 0.9 * pow(warm, 5.0));
    // Scale covers it while it is hot
    surface.roughness = mix(surface.roughness, 0.6, min(warm, 1.0));
}
