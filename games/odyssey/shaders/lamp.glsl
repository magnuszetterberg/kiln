// The glass of a headlight, with the ribs that older cars have
uniform float on = 0.0;

void surface(inout Surface s, Place at) {
    float ribs = 0.75 + 0.25 * sin(at.local.x * 420.0);
    s.base_color.rgb *= ribs;
    s.emissive = vec3(1.0, 0.90, 0.72) * 14.0 * on * ribs;
}
