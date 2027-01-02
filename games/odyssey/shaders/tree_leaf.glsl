// Leaves of TreeGen. The whole part of u is the shade of each leaf, see treegen.mjs.
uniform float shades = 32.0;
uniform float thick = 0.25;    // how much more needles cover when they are small, because there are fewer of them than on a real tree
uniform float pixels = 1024.0;  // of the picture, in each direction
// Makes this level as bright as the others, see match() in billboards.py
uniform float red = 1.0;
uniform float green = 1.0;
uniform float blue = 1.0;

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
    // Kiln adds shadows of its own between leaves, so the inner ones only need a part of it
    float shade = pow(floor(at.uv.x) / shades, 0.8);
    s.base_color.rgb *= shade * vec3(red, green, blue);
    s.base_color.rgb = real_leaf(s.base_color.rgb, at.middle, ball);
    // Needles that are thinner than a pixel: each pixel decides by chance, as often as they cover it. Antialiasing takes the
    // average of some frames, so a branch stays as fine as it is. With an edge at a fixed alpha, needles vanish, or they melt
    // together into one broad leaf
    float small = log2(max(1.0, pixels * max(length(dFdx(at.uv.yy)), length(dFdy(at.uv.yy)))));
    float chance = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 5.588238 * floor(mod(at.time * 60.0, 64.0)), vec2(0.06711056, 0.00583715))));
    s.base_color.a = s.base_color.a * (1.0 + thick * min(small, 2.0)) > mix(0.43, 0.16 + 0.56 * chance, clamp(small, 0.0, 1.0)) ? 1.0 : 0.0;
    s.roughness = 1.0;
    vec3 out_ = at.position - at.middle;
    light_crown(s, out_ / max(length(out_), 1e-4) * length(at.local) / tall, at.middle);
    vec3 crown = normalize(vec3(out_.x, 0.45 * length(out_.xz) + 0.1, out_.z));
    // The sheets are seen from both sides, and light falls on the side that is seen
    if (dot(crown, at.view) < 0.0) crown = normalize(crown - 1.1 * dot(crown, at.view) * at.view);
    s.normal = normalize(mix(s.normal, crown, 0.55));
}
