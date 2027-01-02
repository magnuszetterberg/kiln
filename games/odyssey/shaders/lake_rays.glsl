// Beams of light in a lake. Waves collect the light of the sun like lenses, and dust shows where it goes on below them.
// Balls of several sizes are around the camera. Each adds up the light from the ball before to itself, so what stands in the lake
// hides what is behind it.
uniform float level = 0.0;   // height of the surface in the world
uniform float from_ = 0.0;   // the radius of the ball before
uniform float far_ = 5.0;    // the radius of this one
uniform float strong = 1.0;

// The surface of the lake would hide what is above it, so there the balls are flat, a little below the waves
void vertex(inout vec3 position, inout vec3 normal, Place at) {
    vec3 eye = at.middle, to = position - eye;
    float room = level - 0.12 - eye.y;
    if (to.y > room) position = eye + to * max(room, 0.01) / to.y;
}

void surface(inout Surface s, Place at) {
    // The sun stands in the east, and water bends its light
    const vec3 sun = vec3(0.60, 0.795, -0.06);
    vec3 eye = at.middle;
    float last = min(far_, distance(at.position, eye));
    float t = at.time;
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3 light = vec3(0.0);
    for (int i = 0; i < 8 && last > from_; i++) {
        float way = mix(from_, last, (float(i) + grain) / 8.0);
        vec3 p = eye - at.view * way;
        float down = level - p.y;
        if (down < 0.05) break;
        vec2 enters = p.xz + sun.xz / sun.y * down;
        // Further down, they are wider and softer
        float fine = noise(vec3(enters * 2.9, t * 0.35)), wide = noise(vec3(enters * 0.95 + 7.0, t * 0.16));
        float beam = smoothstep(0.50, 0.95, 0.55 * wide + 0.45 * mix(fine, 0.52, smoothstep(2.0, 11.0, down)) + 0.10);
        light += beam * exp(-0.16 * down) * smoothstep(0.05, 0.8, down) * exp(-way * vec3(0.150, 0.075, 0.110));
    }
    // One sees them best toward the sun
    float toward = max(dot(-at.view, sun), 0.0);
    s.base_color = vec4(0.0, 0.0, 0.0, 0.02);
    s.metallic = 1.0;
    s.roughness = 1.0;
    s.emissive = 50.0 * strong * max(last - from_, 0.0) / 8.0 * light * (0.22 + 1.3 * toward * toward * toward) * vec3(0.95, 1.0, 0.72);
}
