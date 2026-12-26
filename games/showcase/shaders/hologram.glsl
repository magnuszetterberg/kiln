// Lines of light that run up a thing, which also breaks up into nothing.

uniform float lines = 14.0;   // per meter
uniform float missing = 0.0;  // the share that is gone

void surface(inout Surface surface, Place at) {
    const float line = 0.5 + 0.5 * sin((at.position.y * lines - at.time * 0.6) * 6.283);
    const float rim = pow(1.0 - abs(dot(at.normal, at.view)), 2.0);
    surface.emissive *= 0.3 + 1.6 * line * line + 4.0 * rim;
    const float grain = clouds(at.local * 5.0, 3);
    const float edge = smoothstep(missing, missing + 0.06, grain + 0.001);
    surface.base_color.a *= edge * (0.5 + 0.5 * line);
    surface.emissive += vec3(0.3, 2.0, 2.4) * edge * (1.0 - edge) * 4.0;
}
