// Turns a thing into lines of light, from the ground up, with a burning edge in between.

uniform float height = 0.0;  // up to where it is light, in meters above the entity

void surface(inout Surface surface, Place at) {
    const float place = at.position.y - at.middle.y + 0.10 * (clouds(at.local * 9.0, 3) - 0.5);
    const float over = place - height;
    if (over < 0.0) {
        const float line = 0.5 + 0.5 * sin((at.position.y * 34.0 - at.time * 1.6) * 6.283);
        const float across = 0.5 + 0.5 * sin(at.local.x * 120.0);
        const float rim = pow(1.0 - abs(dot(at.normal, at.view)), 2.0);
        surface.base_color.rgb = vec3(0.01);
        surface.roughness = 0.25;
        surface.emissive = vec3(0.05, 0.75, 1.0) * (1.6 * pow(line, 6.0) + 5.0 * rim + 0.5 * pow(across, 12.0));
    }
    surface.emissive += vec3(9.0, 2.6, 0.5) * exp(-abs(over) * 60.0);
}
