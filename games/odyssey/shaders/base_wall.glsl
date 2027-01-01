// The walls, ceilings, and the outside of the base: plates with soft edges, screws, and some dust that was carried in
uniform float wide = 2.0;     // size of a plate in meters
uniform float high = 1.5;
uniform float light = 0.42;   // how white it is
uniform float low = 0.0;      // below this height it has another color
uniform float outside = 0.0;  // 1 for what the sun and the dust of the moon reach

void surface(inout Surface s, Place at) {
    vec3 p = at.position, n = abs(at.normal);
    vec2 on = n.y > 0.6 ? p.xz : n.x > n.z ? p.zy : p.xy;
    vec3 across = n.y > 0.6 ? vec3(1, 0, 0) : n.x > n.z ? vec3(0, 0, 1) : vec3(1, 0, 0), up = n.y > 0.6 ? vec3(0, 0, 1) : vec3(0, 1, 0);
    vec2 size = vec2(wide, high), cell = floor(on / size), in_ = fract(on / size) * size;
    float pixel = length(fwidth(on)) * 0.7 + 0.0004;
    if (random(cell + 3.0) < 0.35) { size.x *= 0.5; cell.x = floor(on.x / size.x) + 91.0; in_.x = mod(on.x, size.x); }
    vec2 edge = min(in_, size - in_);
    float gap = (1.0 - smoothstep(0.006, 0.008 + pixel, min(edge.x, edge.y))) * min(1.0, 0.02 / pixel);
    // The edges of each plate are round
    vec2 roll = vec2(in_.x < size.x * 0.5 ? -1.0 : 1.0, in_.y < size.y * 0.5 ? -1.0 : 1.0) * (1.0 - smoothstep(0.008, 0.030, edge)) * (1.0 - smoothstep(0.004, 0.02, pixel));
    s.normal = normalize(s.normal + 0.6 * (across * roll.x + up * roll.y));
    vec2 from = abs(edge - 0.06);
    float screw = (1.0 - smoothstep(0.011, 0.011 + pixel, length(from))) * step(pixel, 0.012);
    vec3 photo = image(on / 2.0).rgb;
    float worn = clouds(p * 1.3, 4), fine = clouds(p * vec3(7.0), 3);
    vec3 color = vec3(light) * vec3(1.0, 0.995, 0.965) * (0.86 + 0.16 * random(cell)) * (0.75 + 0.5 * dot(photo, vec3(0.33)) / 0.5 * 0.5);
    if (low > 0.0 && n.y < 0.6) {
        float line = smoothstep(low - 0.01, low + 0.01, p.y);
        color = mix(vec3(0.085, 0.092, 0.10) * (0.8 + 0.4 * fine), color, line);
        color = mix(color, vec3(0.52, 0.22, 0.02), (1.0 - smoothstep(0.045, 0.05 + pixel, abs(p.y - low - 0.05))));
    }
    float dust = smoothstep(0.45, 0.75, worn) * 0.25 + (1.0 - smoothstep(0.0, 0.7, p.y)) * (0.25 + 0.35 * outside) * step(n.y, 0.6);
    color = mix(color, vec3(0.13, 0.125, 0.12), clamp(dust + outside * 0.25 * fine, 0.0, 0.8));
    s.base_color.rgb = color * (1.0 - 0.85 * gap) * (1.0 - 0.6 * screw);
    s.roughness = mix(0.45, 0.8, clamp(dust * 2.0 + 0.4 * fine, 0.0, 1.0));
    s.metallic = 0.0;
}
