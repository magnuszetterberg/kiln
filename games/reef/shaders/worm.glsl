// Worms that live in tubes, with crowns that catch food. They vanish into the tube at once, and come out slowly.
uniform float red = 0.9;
uniform float green = 0.2;
uniform float blue = 0.1;
uniform float open = 1.0;

void vertex(inout vec3 position, inout vec3 normal, Place at) {
    if (at.uv.y < 1.0) return;
    vec3 p = position - at.middle;
    p.xz += 0.004 * open * at.uv.x * vec2(sin(at.time * 1.1 + 40.0 * p.x), cos(at.time * 0.9 + 40.0 * p.z));
    // Straight down, because the shader does not know where the tube is
    vec3 hidden = p - vec3(0.0, 0.6, 0.0);
    position = at.middle + mix(hidden, p, smoothstep(0.0, 1.0, open));
}

void surface(inout Surface s, Place at) {
    vec3 c = vec3(red, green, blue);
    if (at.uv.y < 1.0) c = vec3(0.45, 0.38, 0.28);
    else c = mix(c * 0.6, mix(c, vec3(1.0), 0.45 * step(0.5, fract(at.uv.x * 3.0 + at.uv.y * 7.0))), at.uv.x);
    s.base_color.rgb = clamp(c, 0.0, 1.0);
    // Tubes are rough lime with rings of growth. Crowns are rows of thin, wet hairs
    float detail = 1.0 - smoothstep(0.001, 0.006, length(fwidth(at.local)));
    float tube = 1.0 - step(1.0, at.uv.y);
    float h = tube > 0.5 ? 0.5 * noise(at.local * 240.0) + 0.5 * noise(vec3(1.0, at.local.y * 160.0, 1.0)) : 0.5 + 0.5 * sin(at.uv.x * 170.0);
    h = mix(0.5, h, detail);
    vec3 across = dFdx(at.position), up_ = dFdy(at.position);
    vec3 r1 = cross(up_, s.normal), r2 = cross(s.normal, across);
    float area = dot(across, r1);
    s.normal = normalize(max(abs(area), 1e-12) * s.normal - sign(area) * (dFdx(h) * r1 + dFdy(h) * r2) * 0.0012);
    s.base_color.rgb *= 0.65 + 0.7 * h;
    s.roughness = tube > 0.5 ? 0.90 - 0.20 * h : 0.48 - 0.20 * h;
    s.emissive = c * c * 0.12 * step(1.0, at.uv.y);
}
