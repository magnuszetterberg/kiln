// Cloth in the wind. It is held at X 0, and moves more the farther it is from there.

uniform float wind = 1.0;
uniform float size = 0.22;  // of the waves, in meters

float push(vec2 place, float time) {
    const float free = smoothstep(0.0, 1.2, place.x);
    return free * size * (sin(place.x * 3.4 - time * 5.0 * wind + place.y * 0.8) +
                          0.45 * sin(place.x * 6.1 - time * 8.3 * wind - place.y * 1.7));
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    const float here = push(at.local.xy, at.time);
    const float slope = (push(at.local.xy + vec2(0.05, 0.0), at.time) - here) / 0.05;
    position.z += here;
    normal = normalize(normal - vec3(slope, 0.0, 0.0) * normal.z);
}

void surface(inout Surface surface, Place at) {
    // A yellow cross on blue.
    const bool cross_here = abs(at.local.x - 0.95) < 0.2 || abs(at.local.y) < 0.2;
    surface.base_color.rgb = cross_here ? vec3(0.9, 0.6, 0.02) : vec3(0.01, 0.12, 0.4);
    surface.roughness = 0.75 + 0.15 * noise(at.local.xy * 90.0);
}
