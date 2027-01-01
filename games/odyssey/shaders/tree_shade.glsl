// The shadow of a tree that is not close: a picture of the tree that stands in its trunk and turns to the sun. This takes 2
// triangles instead of thousands, so even a low sun can shine through the whole forest. See also tree_billboard.glsl.
// The moon is always opposite to the sun, so the same surface is right for both.
uniform float wide = 20.0;  // meters that a picture shows, in both directions
uniform float base = -0.5;  // the height of its lower edge
uniform float gaps = 0.25;  // share of it that lets light through, see tree_leaf_shade.glsl
uniform float behind = 0.35; // how far it stands behind the trunk, in widths, see vertex()
uniform float from = 40.0;  // meters from the camera to where it starts to take over from the mesh
uniform float to = 50.0;    // and to where it has

const float VIEWS = 16.0, TURN = 6.2831853;

// Before sunrise, the mesh casts the shadow of a close tree, because lamps need it too
bool by_day() { return frame.air_sun.y > 0.0; }

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    vec3 arm = position - at.middle;
    float turn = atan(arm.x, arm.z) - atan(at.local.x, at.local.z);
    float size = length(position - at.middle) / max(length(at.local), 1e-4);
    // This uses a name from inside of Kiln, because Place does not say where the sun is
    float c = atan(frame.air_sun.x, frame.air_sun.z);
    position = at.middle + size * wide * vec3(cos(c), 0.0, -sin(c)) * at.local.x;
    position.y += size * (base + wide * (0.5 - at.local.z));
    // By day, it stands behind the whole crown instead. Along the rays, so that its shadow falls on the same places as before, but
    // not on the tree itself: it would cut through a crown in a hard line, and through a picture of it in another one. The
    // shaders of the leaves and of the billboards know the dark side of a crown by themselves.
    if (by_day()) position -= normalize(frame.air_sun.xyz) * behind * size * wide;
    // How far up it looks tells the pixels how the tree is turned, which they cannot know otherwise
    normal = normalize(vec3(sin(c), 1.0 + 0.4 * fract(turn / TURN), cos(c)));
}

void surface(inout Surface s, Place at) {
    float c = atan(frame.air_sun.x, frame.air_sun.z);
    float turn = (at.normal.y / length(at.normal.xz) - 1.0) / 0.4;
    float view = mod(floor((turn - c / TURN) * VIEWS + 0.5), VIEWS);
    vec2 uv = clamp(at.uv, 0.006, 0.994);
    vec4 color = image((vec2(mod(view, 4.0), floor(view / 4.0)) + uv) / vec2(8.0, 4.0));
    float small = log2(max(1.0, 256.0 * max(length(dFdx(at.uv)), length(dFdy(at.uv)))));
    // The sun goes through a whole tree here, and not only through one layer of leaves, so there are fewer gaps than there
    float share = (distance(at.middle.xz, frame.camera_position.xz) - from) / (to - from);
    float there = (1.0 - gaps) * (by_day() ? 1.0 : clamp(share, 0.0, 1.0));
    bool solid = random(vec3(floor(uv * wide * 20.0 * 6.0), view)) < there;
    s.base_color = vec4(0.0, 0.0, 0.0, solid ? color.a * (1.0 + 0.3 * small) : 0.0);
}
