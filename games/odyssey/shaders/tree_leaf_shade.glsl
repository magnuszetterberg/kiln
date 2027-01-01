// What leaves of TreeGen look like to the sun. In a real crown, light goes through leaves and between them, and there are more and
// smaller gaps than in this one, whose shadows would be black spots. So some leaves have no shadow. Which ones belongs to the
// tree and not to the shadow map, or the light would flicker while the sun moves.
uniform float gaps = 0.45;  // share of them
uniform float from = 40.0;  // meters from the camera to where the shadow of tree_shade.glsl starts to take over
uniform float to = 50.0;    // and to where it has

void surface(inout Surface s, Place at) {
    float share = (distance(at.middle.xz, frame.camera_position.xz) - from) / (to - from);
    // By day, tree_shade.glsl casts the shadows of all trees
    float gone = frame.air_sun.y > 0.0 ? 1.0 : gaps + (1.0 - gaps) * clamp(share, 0.0, 1.0);
    s.base_color.a *= 1.0 + 0.25 * log2(max(1.0, 1024.0 * max(length(dFdx(at.uv.yy)), length(dFdy(at.uv.yy)))));
    if (random(floor(at.local * 7.0)) < gone) s.base_color.a = 0.0;
}
