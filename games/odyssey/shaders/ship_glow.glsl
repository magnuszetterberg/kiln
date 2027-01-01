// The fire in the engines, and the two lamps in the nose
uniform float push = 0.0;   // of the large engines, 0 to 1
uniform float lift = 0.0;   // of the small ones below
uniform float lamps = 0.0;

void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    bool lamp = p.z < -4.0, large = abs(p.x) > 2.0;
    float r = lamp ? length(vec2(abs(p.x) - 0.62, p.y - 1.04)) / 0.105 : large ? length(vec2(abs(p.x) - 2.95, p.y - 1.75)) / 0.235 : length(vec2(abs(p.x) - 1.05, p.z - (p.z > 0.0 ? 2.1 : -1.9))) / 0.115;
    float flicker = 0.85 + 0.3 * noise(vec3(p.xy * 9.0, at.time * 21.0));
    s.base_color.rgb = vec3(lamp ? 0.5 : 0.03);
    s.roughness = lamp ? 0.1 : 0.8;
    vec3 fire = mix(vec3(0.75, 0.88, 1.0), vec3(0.16, 0.38, 1.0), smoothstep(0.1, 1.0, r)) * (1.25 - r * 0.8) * flicker;
    s.emissive = lamp ? vec3(1.0, 0.95, 0.86) * 30.0 * lamps * (1.2 - r) : fire * 45.0 * (large ? push : lift);
}
