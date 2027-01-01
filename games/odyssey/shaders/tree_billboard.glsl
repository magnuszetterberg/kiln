// A tree far away: one of 16 pictures of it, on a surface that turns to the camera. See billboards.py, which makes the pictures.
// The left half of the image has the colors, and the right half the normals, so that the sun and the sky light it like a mesh.
// The mesh is the built-in plane, 1 m wide. Its vertices are moved to where the picture belongs.
uniform float wide = 20.0;  // meters that a picture shows, in both directions
uniform float base = -0.5;  // the height of its lower edge
// Makes the colors as bright as those of the mesh in the same light, see match() in billboards.py
uniform float red = 1.0;
uniform float green = 1.0;
uniform float blue = 1.0;
// The same for where the sun has no shadows any more
uniform float lit_red = 1.0;
uniform float lit_green = 1.0;
uniform float lit_blue = 1.0;
uniform float shadows = 160.0;  // meters to there
uniform float ahead = 0.0;      // how far it is in front of the trunk, so that the shadow of the tree falls on it as on the branches
uniform float marked = 0.0;     // 1 shows in orange what is a billboard

const float VIEWS = 16.0, TURN = 6.2831853;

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
    position = mix(position, eye, min(size * ahead / max(distance(at.middle, eye), 1e-3), 0.9));
    // Light from behind this is left out completely, so it also looks up. How far up tells the pixels how the tree is
    // turned, which they cannot know otherwise
    normal = normalize(vec3(sin(c), 1.0 + 0.4 * fract(turn / TURN), cos(c)));
}

void surface(inout Surface s, Place at) {
    float c = to_camera(at.middle);
    float turn = (at.normal.y / length(at.normal.xz) - 1.0) / 0.4;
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
    // Smaller images have thinner branches, so they need less to be solid
    float small = log2(max(1.0, 256.0 * max(length(dFdx(at.uv)), length(dFdy(at.uv)))));
    // Without shadows, it has to be darker at the ground by itself, where other trees stand in the light
    float without = smoothstep(0.9, 1.0, distance(at.middle, frame.camera_position.xyz) / shadows);
    vec3 own = mix(vec3(red, green, blue), vec3(lit_red, lit_green, lit_blue) * (1.0 - 0.75 * smoothstep(0.25, 1.0, at.uv.y)), without);
    s.base_color = vec4(color.rgb * own, color.a * (1.0 + 0.3 * small));
    s.base_color.rgb = mix(s.base_color.rgb, vec3(0.9, 0.22, 0.02) * (0.25 + 4.0 * color.g), marked);
    s.normal = normalize(vec3(cos(c) * n.x + sin(c) * n.z, n.y, cos(c) * n.z - sin(c) * n.x) + vec3(0.0, 1e-4, 0.0));
    s.roughness = 1.0;
    s.metallic = 0.7;
}
