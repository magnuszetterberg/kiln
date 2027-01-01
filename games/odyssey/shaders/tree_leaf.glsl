// Leaves of TreeGen. The whole part of u is the shade of each leaf, see treegen.mjs.
uniform float shades = 32.0;
// Makes this level as bright as the others, see match() in billboards.py
uniform float red = 1.0;
uniform float green = 1.0;
uniform float blue = 1.0;

void surface(inout Surface s, Place at) {
    // Kiln adds shadows of its own between leaves, so the inner ones only need a part of it
    float shade = pow(floor(at.uv.x) / shades, 0.6);
    s.base_color.rgb *= shade * vec3(red, green, blue);
    // Leaves that are smaller than a pixel would vanish, since smaller images have less alpha
    float small = log2(max(1.0, 1024.0 * max(length(dFdx(at.uv.yy)), length(dFdy(at.uv.yy)))));
    s.base_color.a *= 1.0 + 0.25 * small;
    s.roughness = 1.0;
    vec3 out_ = at.position - at.middle;
    vec3 crown = normalize(vec3(out_.x, 0.45 * length(out_.xz) + 0.1, out_.z));
    // The sheets are seen from both sides, and light falls on the side that is seen
    if (dot(crown, at.view) < 0.0) crown = normalize(crown - 1.1 * dot(crown, at.view) * at.view);
    s.normal = normalize(mix(s.normal, crown, 0.75));
}
