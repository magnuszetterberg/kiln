// The cabin: a floor with plates that do not slip, walls with quilted pads, covers with screws and signs, and black around the front window.
// The image has the signs, see marks() in tools/surfaces.py
float pixel;

vec3 sign_(vec3 color, vec2 q, vec4 box, float shown) {
    vec2 uv = mix(box.xy, box.zw, clamp(vec2(q.x, -q.y) * 0.5 + 0.5, 0.0, 1.0)) / vec2(2048.0, 1024.0);
    vec4 mark = image(uv);
    return mix(color, mark.rgb * 0.62, mark.a * shown * step(max(abs(q.x), abs(q.y)), 0.99));
}

void surface(inout Surface s, Place at) {
    vec3 p = at.local, flat_ = abs(at.normal);
    pixel = length(fwidth(p)) * 0.7 + 0.0003;
    float grain = clouds(p * 9.0, 3);
    float close = 1.0 - smoothstep(0.0015, 0.006, pixel);
    if (flat_.y > 0.9 && p.y < 1.3) {
        vec2 on = p.xz, cell = fract(vec2(on.x + on.y, on.x - on.y) / 0.075) - 0.5;
        float turn = mod(floor((on.x + on.y) / 0.075) + floor((on.x - on.y) / 0.075), 2.0);
        vec2 way = turn > 0.5 ? cell : cell.yx;
        float far = max(abs(way.x) - 0.34, abs(way.y) - 0.07), knob = (1.0 - smoothstep(0.0, 0.06, far)) * (1.0 - smoothstep(0.006, 0.02, pixel));
        vec2 rim = (turn > 0.5 ? vec2(sign(way.x) * step(0.30, abs(way.x)), sign(way.y)) : vec2(sign(way.y), sign(way.x) * step(0.30, abs(way.x)))) * smoothstep(-0.05, 0.0, far) * (1.0 - smoothstep(0.03, 0.07, far)) * close;
        s.normal = normalize(s.normal + 0.5 * vec3(rim.x + rim.y, 0.0, rim.x - rim.y) * 0.707);
        vec2 near = (0.5 - abs(fract((on + vec2(0.45, 0.2)) / vec2(0.9, 1.0)) - 0.5)) * vec2(0.9, 1.0);
        float gap = 1.0 - smoothstep(0.0025, 0.0035 + pixel, min(near.x, near.y));
        float screw = (1.0 - smoothstep(0.009, 0.010 + pixel, length(near - 0.035))) * close;
        // Where people walk, it is polished, and it has soil from outside on it
        float walked = exp(-pow(on.x / 0.55, 2.0)) * smoothstep(-1.2, 0.0, on.y) + exp(-pow((on.y - 0.7) / 0.5, 2.0)) * step(on.x, 0.0);
        float soil = smoothstep(0.48, 0.70, clouds(p * 5.0 + 3.0, 4)) * (1.0 - 0.8 * knob) * (0.3 + 0.7 * walked);
        vec3 color = vec3(0.060, 0.061, 0.064) * (0.75 + 0.5 * grain) * (1.0 + (0.5 + 1.2 * walked) * knob);
        s.base_color.rgb = mix(color, vec3(0.085, 0.070, 0.050), 0.6 * soil) * (1.0 - 0.8 * gap) * (1.0 - 0.4 * screw);
        s.roughness = clamp(0.58 - 0.16 * knob - 0.14 * walked * knob + 0.35 * soil + 0.10 * (grain - 0.5), 0.15, 1.0);
        s.metallic = 0.55 * (1.0 - soil);
        return;
    }
    bool roof = flat_.y > 0.6, wall = flat_.x > flat_.z;
    vec2 on = roof ? vec2(p.z, p.x) : wall ? vec2(p.z, p.y - 1.1) : vec2(p.x, p.y - 1.1);
    vec3 u = roof || wall ? vec3(0, 0, 1) : vec3(1, 0, 0), v = roof ? vec3(1, 0, 0) : vec3(0, 1, 0);
    vec2 size = roof ? vec2(0.95, 0.74) : vec2(0.95, 0.66), cell = floor(on / size), in_ = (fract(on / size) - 0.5) * size, near = 0.5 * size - abs(in_);
    if (random(cell + 2.0) < 0.40) { size.x *= 0.5; cell.x = floor(on.x / size.x) + 57.0; in_ = (fract(on / size) - 0.5) * size; near = 0.5 * size - abs(in_); }
    float kind = random(cell + 9.0), edge = min(near.x, near.y), gap = 1.0 - smoothstep(0.003, 0.004 + pixel, edge);
    vec2 bend = sign(in_) * (1.0 - smoothstep(0.004, 0.022, near)) * (1.0 - smoothstep(0.004, 0.016, pixel));
    vec3 color = vec3(0.37, 0.362, 0.338) * (0.94 + 0.10 * random(cell + 4.0)), s1;
    float rough = 0.62;
    if (kind < 0.62) {
        // Cloth over foam, sewn together in squares
        vec2 quilt = vec2(in_.x + in_.y, in_.x - in_.y) / 0.118, q = fract(quilt) - 0.5;
        vec2 hill = vec2(sin(6.2832 * q.x), sin(6.2832 * q.y)) * -0.5;  // high in the middle of each square
        bend = bend * 1.2 - vec2(hill.x + hill.y, hill.x - hill.y) * 0.30 * (1.0 - smoothstep(0.008, 0.030, pixel));
        float sewn = min(0.5 - abs(q.x), 0.5 - abs(q.y)) * 0.118 * 0.707;
        float fold = noise(vec3(on * 21.0, kind * 90.0), s1);
        bend += s1.xy * 0.10;
        float weave = sin(on.x * 2600.0) * sin(on.y * 2600.0) * (1.0 - smoothstep(0.0003, 0.0011, pixel));
        float thread = (1.0 - smoothstep(0.0009, 0.0011 + pixel, sewn)) * step(0.35, fract((abs(q.x) > abs(q.y) ? q.y : q.x) * 16.0)) * close;
        color *= vec3(1.04, 1.03, 0.99) * (0.94 + 0.05 * weave) * (0.72 + 0.28 * smoothstep(0.0, 0.020, sewn) + 0.10 * (fold - 0.5));
        color = mix(color, vec3(0.30, 0.25, 0.17), 0.65 * thread);
        rough = 0.95;
    } else {
        // A cover that somebody can open
        vec2 from = abs(near - 0.030);
        float screw = (1.0 - smoothstep(0.0065, 0.0070 + pixel, length(from))) * close;
        float slot = screw * (1.0 - smoothstep(0.0010, 0.0016 + pixel, abs(dot(near - 0.030, vec2(0.6, 0.8)))));
        float inner = min(near.x, near.y) - 0.062;
        float groove = (1.0 - smoothstep(0.0015, 0.0025 + pixel, abs(inner))) * close;
        color = mix(color * 0.90, vec3(0.20, 0.20, 0.20), screw) * (1.0 - 0.6 * slot) * (1.0 - 0.45 * groove);
        rough = 0.48 + 0.15 * (grain - 0.5);
        float way = wall ? sign(p.x) : -sign(p.z);
        vec2 q = vec2(in_.x * way, in_.y);
        if (!roof) {
            if (kind > 0.84) color = sign_(color, (q - vec2(0.0, 0.16)) / vec2(0.105, 0.042), vec4(1208, 678, 2032, 1012), 1.0);
            else color = sign_(color, (q - vec2(0.0, -0.17)) / vec2(0.110, 0.049), vec4(396, 670, 1166, 1010), 0.9);
        }
        if (kind > 0.74 && kind < 0.84) {
            // Air comes out between these
            float slat = fract(in_.y / 0.022), here = step(abs(in_.y), 0.11) * step(abs(in_.x), 0.5 * size.x - 0.10);
            color *= 1.0 - 0.88 * here * smoothstep(0.35, 0.55, slat) * smoothstep(1.0, 0.8, slat);
            bend.y += here * 0.8 * (slat - 0.4) * close;
        }
    }
    // Hands have touched it between the knees and the head
    float touched = smoothstep(1.3, 1.7, p.y) * smoothstep(2.6, 2.1, p.y) * smoothstep(0.50, 0.75, clouds(p * vec3(3.1, 4.0, 3.1) + 9.0, 4));
    color = mix(color, vec3(0.19, 0.165, 0.125), 0.28 * touched + 0.12 * smoothstep(0.5, 0.8, grain));
    // Around the front it is black, so that nothing shines in the window
    float black = 1.0 - smoothstep(-1.92, -1.90, p.z);
    color = mix(color, vec3(0.014) * (0.8 + 0.5 * grain), black);
    s.normal = normalize(s.normal + 0.40 * (u * bend.x + v * bend.y));
    s.base_color.rgb = color * (1.0 - 0.80 * gap);
    s.roughness = clamp(rough, 0.2, 1.0);
}
