// Leaves of TreeGen. The whole part of u is the shade of each leaf, see treegen.mjs.
uniform float shades = 32.0;
// Makes this level as bright as the others, see match() in billboards.py
uniform float red = 1.0;
uniform float green = 1.0;
uniform float blue = 1.0;
uniform float inner = 0.35;  // how much light bounces between the leaves at noon

// Light that bounces between the leaves of a crown, which shadow maps do not know about: without it, the side away from the sun
// is black. It fades toward the ground. This uses a name from inside of Kiln, because Place does not say where the sun is.
vec3 bounced(vec3 color, float up) {
    return color * vec3(1.0, 0.93, 0.72) * inner * smoothstep(0.03, 0.55, frame.air_sun.y) * mix(0.25, 1.0, up);
}

// How much sunlight a crown lets through to this side of it. All levels of a tree use this in place of their own shadow, which
// would look different on each of them, so that trees changed from dark to light when the camera came closer. Before sunrise,
// there are only real shadows, because most light is from lamps then.
uniform float dark = 0.45;
float day() { return smoothstep(0.0, 0.05, frame.air_sun.y); }
float own_shade(vec3 outward) {
    if (frame.air_sun.y <= 0.0) return 1.0;
    return mix(1.0, mix(dark, 1.0, smoothstep(-0.7, 0.7, dot(normalize(outward), normalize(frame.air_sun.xyz)))), day());
}

void surface(inout Surface s, Place at) {
    // Kiln adds shadows of its own between leaves, so the inner ones only need a part of it
    float shade = pow(floor(at.uv.x) / shades, 0.6);
    s.base_color.rgb *= shade * vec3(red, green, blue);
    // Leaves that are smaller than a pixel would vanish, since smaller images have less alpha
    float small = log2(max(1.0, 1024.0 * max(length(dFdx(at.uv.yy)), length(dFdy(at.uv.yy)))));
    s.base_color.a *= 1.0 + 0.25 * small;
    s.roughness = 1.0;
    vec3 out_ = at.position - at.middle;
    s.emissive += bounced(s.base_color.rgb, smoothstep(1.0, 9.0, out_.y));
    vec3 crown = normalize(vec3(out_.x, 0.45 * length(out_.xz) + 0.1, out_.z));
    s.base_color.rgb *= own_shade(crown);
    // The sheets are seen from both sides, and light falls on the side that is seen
    if (dot(crown, at.view) < 0.0) crown = normalize(crown - 1.1 * dot(crown, at.view) * at.view);
    s.normal = normalize(mix(s.normal, crown, 0.75));
}
