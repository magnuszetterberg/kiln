// Leaves of TreeGen. The whole part of u is the shade of each leaf, see treegen.mjs.
uniform float shades = 32.0;

void surface(inout Surface s, Place at) {
    float shade = floor(at.uv.x) / shades;
    s.base_color.rgb *= shade;
    // Leaves that are smaller than a pixel would vanish, since smaller images have less alpha
    float small = log2(max(1.0, 1024.0 * max(length(dFdx(at.uv.yy)), length(dFdy(at.uv.yy)))));
    s.base_color.a *= 1.0 + 0.25 * small;
}
