// A tree far away: one of 16 pictures of it, on a surface that turns to the camera. See billboards.py, which makes the pictures.
// The left half of the image has the colors, and the right half the normals, so that the sun and the sky light it like a mesh.
// The mesh is the built-in plane, 1 m wide. Its vertices are moved to where the picture belongs.
uniform float wide = 20.0;  // meters that a picture shows, in both directions
uniform float base = -0.5;  // the height of its lower edge
// Makes the colors as bright as those of the mesh in the same light, see match() in billboards.py
uniform float red = 1.0;
uniform float green = 1.0;
uniform float blue = 1.0;
// By day, real leaves get more or less light than a picture, depending on where the sun is: see match_trees.py, which finds these
uniform float toward = 0.0;   // for a sun behind the camera, and the opposite for one behind the tree
uniform float across = 0.0;   // for both of these, and not for one at the side
uniform float above = 0.0;    // for a high sun
uniform float low = 0.0;      // for a low sun behind the camera, and the opposite for one behind the tree
uniform float always = 0.0;
uniform float shadows = 160.0;  // meters to there
uniform float ahead = 0.0;      // how far it is in front of the trunk, so that the shadow of the tree falls on it as on the branches
uniform float marked = 0.0;     // 1 shows in orange what is a billboard

const float VIEWS = 16.0, TURN = 6.2831853;
const float PLANE = 20.0;  // as in tools/drive.py

// The direction to the camera as an angle around Y, 0 toward +Z. The same for all of one tree.
// This uses a name from inside of Kiln, because Place does not say where the camera is.
float to_camera(vec3 middle) {
    vec2 way = frame.camera_position.xz - middle.xz;
    return atan(way.x, way.y);
}

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    vec3 arm = position - at.middle;
    float turn = atan(arm.x, arm.z) - atan(at.local.x, at.local.z);
    float size = length(position - at.middle) / max(length(at.local), 1e-4);
    float c = to_camera(at.middle);
    position = at.middle + size * wide * vec3(cos(c), 0.0, -sin(c)) * at.local.x;
    position.y += size * (base + wide * (0.5 - at.local.z));
    // Toward the camera, and as much smaller, so that it covers the same part of the picture
    vec3 eye = frame.camera_position.xyz;
    position = mix(position, eye, min((frame.air_sun.y > 0.0 ? 0.0 : size * ahead) / max(distance(at.middle, eye), 1e-3), 0.9));
    // Kiln leaves out all light from behind a surface. So this one looks up, where the sun and the moon are: if it looked at
    // the camera, a tree would turn dark all at once when the sun gets behind it. How far it leans tells the pixels how the
    // tree is turned, which they cannot know otherwise
    normal = normalize(vec3(sin(c), 1.0 / (0.01 + 0.04 * fract(turn / TURN)), cos(c)));
}

// --- Light in a crown. The same lines are in tree_leaf.glsl, tree_bark.glsl, and tree_billboard.glsl, and tools/drive.py checks it
// Shadow maps are not used for the shadow of a tree on itself: every level of a tree would get another one, so that trees
// changed from dark to light when the camera came closer. Instead, this follows the way to the sun through the shape of the
// crown, and looks how deep inside of it a place is. Lengths are in heights of the tree.
uniform float tall = 20.0;    // meters
uniform float broad = 0.24;   // the radius of the crown
uniform float ball = 0.0;     // 0: a cone, as of spruces. 1: round, as of birches

float crown_radius(float y) {
    float h = (y - 0.62) / 0.42;
    return broad * mix(clamp((1.08 - y) / 0.62, 0.0, 1.0), sqrt(max(1.0 - h * h, 0.0)), ball);
}
// Branches grow in bunches, with gaps between them
float leaves_at(vec3 p, vec3 tree) {
    float in_ = (crown_radius(p.y) - length(p.xz)) / broad;
    // Waves instead of noise, which would take 1.5 ms
    vec3 w = sin(p * vec3(31.0, 47.0, 31.0) + tree * 1.7 + 1.9 * sin(p.zxy * vec3(19.0, 23.0, 19.0) + tree.zxy));
    float bunch = 0.5 + 0.19 * (w.x + w.y + w.z);
    return smoothstep(-0.10, 0.30, in_) * step(mix(0.03, 0.20, ball), p.y) * (0.30 + 1.4 * smoothstep(0.30, 0.72, bunch));
}
// How much sunlight comes to a place, and how much light from the sky. At night there are only real shadows, for the lamps.
// This uses a name from inside of Kiln, because Place does not say where the sun is
vec2 crown_light(vec3 p, vec3 tree) {
    float day = smoothstep(0.0, 0.05, frame.air_sun.y);
    if (day <= 0.0) return vec2(1.0);
    vec3 sun = normalize(frame.air_sun.xyz);
    float sum = 0.0, before = 0.0;
    for (int i = 1; i <= 4; i++) {
        float far = broad * 0.11 * float(i * i);
        sum += leaves_at(p + sun * 0.5 * (before + far), tree) * (far - before);
        before = far;
    }
    float deep = clamp((crown_radius(p.y) - length(p.xz)) / broad, 0.0, 1.0);
    float sky = exp(-1.5 * deep) * mix(0.45, 1.0, smoothstep(0.0, 0.75, p.y));
    return mix(vec2(1.0), vec2(exp(-2.6 * sum / broad), sky), day);
}
// Light from the sky that bounces between leaves, and how dark the rest gets
void light_crown(inout Surface s, vec3 p, vec3 tree) {
    if (s.base_color.a < 0.3) return;  // most of a picture of leaves is empty
    vec2 light = crown_light(p, tree);
    s.emissive += s.base_color.rgb * vec3(0.80, 0.95, 0.80) * 0.16 * light.y * smoothstep(0.03, 0.55, frame.air_sun.y);
    s.base_color.rgb *= mix(0.16 + 0.14 * light.y, 1.0, light.x);
    s.shine = 0.35 * light.x;  // what dark leaves would mirror is behind other leaves
}
// --- To here

// Leaves as they are measured: less light and less color than in the pictures, and no two trees are the same green
vec3 real_leaf(vec3 c, vec3 tree, float ball_) {
    float grey = dot(c, vec3(0.25, 0.65, 0.10)), own = fract(sin(dot(tree.xz, vec2(12.9898, 78.233))) * 43758.5453);
    c = mix(vec3(grey), c, 0.62) * mix(1.15, 0.66, ball_);
    return c * mix(vec3(0.88, 0.96, 1.06), vec3(1.16, 1.02, 0.84), own) * (0.85 + 0.3 * fract(own * 7.3));
}

void surface(inout Surface s, Place at) {
    float c = to_camera(at.middle);
    float turn = (length(at.normal.xz) / at.normal.y - 0.01) / 0.04;
    float view = (turn - c / TURN) * VIEWS;
    // Between two pictures, each pixel takes one of them, so that a tree does not jump from one to the next
    bool next = fract(view) > random(vec3(gl_FragCoord.xy, fract(at.time) * 61.0));
    float a = mod(floor(view), VIEWS), b = mod(floor(view) + 1.0, VIEWS);
    vec2 uv = clamp(at.uv, 0.006, 0.994);
    vec2 in_a = (vec2(mod(a, 4.0), floor(a / 4.0)) + uv) / vec2(8.0, 4.0);
    vec2 in_b = (vec2(mod(b, 4.0), floor(b / 4.0)) + uv) / vec2(8.0, 4.0);
    // Both are always read, or the size of a pixel in the image would be wrong where they meet
    vec4 color_a = image(in_a), color_b = image(in_b);
    vec3 bumps_a = image(in_a + vec2(0.5, 0.0)).rgb, bumps_b = image(in_b + vec2(0.5, 0.0)).rgb;
    vec4 color = next ? color_b : color_a;
    vec3 n = (next ? bumps_b : bumps_a) * 2.0 - 1.0;
    // Only leaves, not the bark
    float leaves = smoothstep(1.05, 1.35, color.g / max(color.r, 0.001));
    color.rgb = mix(color.rgb, real_leaf(color.rgb, at.middle, ball), leaves);
    // Smaller images have thinner branches, so they need less to be solid
    float small = log2(max(1.0, 256.0 * max(length(dFdx(at.uv)), length(dFdy(at.uv)))));
    // Without shadows, it has to be darker at the ground by itself, where other trees stand in the light
    float without = smoothstep(0.9, 1.0, distance(at.middle, frame.camera_position.xyz) / shadows);
    vec3 own = vec3(red, green, blue) * (1.0 - 0.75 * without * smoothstep(0.25, 1.0, at.uv.y));
    vec3 sun = frame.air_sun.y > 0.0 ? normalize(frame.air_sun.xyz) : vec3(0.0);
    float facing = dot(sun, at.view);
    own *= exp(smoothstep(0.0, 0.05, frame.air_sun.y) * (always + toward * facing + across * facing * facing + above * sun.y + low * facing * (1.0 - sun.y)));
    s.base_color = vec4(color.rgb * own, color.a * (1.0 + 0.3 * small));
    // The place on the front of the crown that this pixel shows
    vec2 on = vec2((at.uv.x - 0.5) * wide, base + wide * (1.0 - at.uv.y)) * PLANE / tall;
    float round_ = crown_radius(on.y);
    vec3 p = vec3(cos(c), 0.0, -sin(c)) * on.x + vec3(sin(c), 0.0, cos(c)) * 0.75 * sqrt(max(round_ * round_ - on.x * on.x, 0.0));
    p.y = on.y;
    light_crown(s, p, at.middle);
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.9, 0.22, 0.02) * (0.25 + 4.0 * color.g), marked);
    s.normal = normalize(vec3(cos(c) * n.x + sin(c) * n.z, n.y, cos(c) * n.z - sin(c) * n.x) + vec3(0.0, 1e-4, 0.0));
    s.roughness = 1.0;
}
