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
    float gap = (1.0 - smoothstep(0.0035, 0.0045 + pixel, min(edge.x, edge.y))) * min(1.0, 0.012 / pixel);
    // The edges of each plate are round
    vec2 roll = vec2(in_.x < size.x * 0.5 ? -1.0 : 1.0, in_.y < size.y * 0.5 ? -1.0 : 1.0) * (1.0 - smoothstep(0.008, 0.030, edge)) * (1.0 - smoothstep(0.004, 0.02, pixel));
    s.normal = normalize(s.normal + 0.6 * (across * roll.x + up * roll.y));
    vec2 from = abs(edge - 0.06);
    float screw = (1.0 - smoothstep(0.011, 0.011 + pixel, length(from))) * step(pixel, 0.012);
    // Some plates are hatches with a frame and latches, some have slats for the air, and some are pressed so that they are stiff
    float kind = random(cell + 23.0), seen = 1.0 - smoothstep(0.004, 0.020, pixel), dark = 0.0, plain = 1.0;
    vec2 from_middle = in_ - 0.5 * size, side = sign(from_middle), inner = 0.5 * size - abs(from_middle) - 0.17, push = vec2(0.0);
    if (n.y < 0.6 && size.x > 0.8) {
        float depth = min(inner.x, inner.y);
        vec2 toward = inner.x < inner.y ? vec2(side.x, 0.0) : vec2(0.0, side.y);
        if (kind < 0.16) {
            float rim = smoothstep(-0.016, -0.004, depth) * (1.0 - smoothstep(0.0, 0.012, depth));
            push = toward * rim * 1.1;
            dark = (1.0 - smoothstep(0.003, 0.004 + pixel, abs(depth))) * min(1.0, 0.010 / pixel);
            vec2 latch = abs(vec2(from_middle.x, abs(from_middle.y) - 0.5 * size.y + 0.17)) - vec2(0.055, 0.020);
            float on_latch = 1.0 - smoothstep(0.0, pixel + 0.001, max(latch.x, latch.y));
            plain = mix(1.0, 0.45, on_latch);
        } else if (kind < 0.27) {
            float slat = fract(from_middle.y / 0.055), in_side = smoothstep(0.0, 0.006 + pixel, depth);
            push = vec2(0.0, (slat < 0.7 ? 0.55 : -1.0)) * in_side * seen + toward * smoothstep(-0.02, -0.005, depth) * (1.0 - smoothstep(-0.005, 0.005, depth));
            dark = in_side * mix(0.28, smoothstep(0.68, 0.80, slat), seen);
        } else if (kind < 0.42) {
            float wave = sin(from_middle.x * 6.2832 / 0.16);
            push = vec2(wave * 0.45, 0.0) * smoothstep(0.0, 0.03, depth);
        }
    }
    s.normal = normalize(s.normal + 0.55 * seen * (across * push.x + up * push.y));
    vec3 photo = image(on / 2.0).rgb;
    // What runs down from the gaps, and where carts hit the wall
    float runs = smoothstep(0.52, 0.80, noise(vec3(on.x * 17.0, on.y * 0.9, 3.0))) * exp(-(size.y - in_.y) * 2.2) * step(n.y, 0.6);
    float hit = smoothstep(0.70, 0.74, 0.6 * noise(vec3(on * vec2(9.0, 30.0), 1.0)) + 0.4 * noise(vec3(on * 70.0, 5.0))) * (1.0 - smoothstep(0.9, 1.6, p.y)) * step(n.y, 0.6) * (1.0 - outside);
    float worn = clouds(p * 1.3, 4), fine = clouds(p * vec3(7.0), 3);
    vec3 color = vec3(light) * vec3(1.0, 0.995, 0.965) * (0.86 + 0.16 * random(cell)) * (0.75 + 0.5 * dot(photo, vec3(0.33)) / 0.5 * 0.5);
    if (low > 0.0 && n.y < 0.6) {
        float line = smoothstep(low - 0.01, low + 0.01, p.y);
        color = mix(vec3(0.085, 0.092, 0.10) * (0.8 + 0.4 * fine), color, line);
        color = mix(color, vec3(0.52, 0.22, 0.02), (1.0 - smoothstep(0.045, 0.05 + pixel, abs(p.y - low - 0.05))));
    }
    float dust = smoothstep(0.45, 0.75, worn) * 0.25 + (1.0 - smoothstep(0.0, 0.7, p.y)) * (0.25 + 0.35 * outside) * step(n.y, 0.6);
    color = mix(color, vec3(0.13, 0.125, 0.12), clamp(dust + outside * 0.25 * fine, 0.0, 0.8));
    color = mix(color, color * vec3(0.52, 0.47, 0.42), 0.55 * runs);
    color = mix(color, vec3(0.24, 0.23, 0.215), 0.7 * hit);
    s.base_color.rgb = color * plain * (1.0 - 0.86 * dark) * (1.0 - 0.85 * gap) * (1.0 - 0.6 * screw);
    s.roughness = mix(0.45, 0.8, clamp(dust * 2.0 + 0.4 * fine, 0.0, 1.0));
    s.metallic = 0.0;
}
