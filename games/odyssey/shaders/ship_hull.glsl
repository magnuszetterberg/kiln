// Plates with thin seams and rivets, a stripe, what is written on it, black tiles below against the heat, and dirt where the air leaves it.
// The image has the signs, see marks() in tools/surfaces.py
float pixel;

// The gap between two plates, and how the edges of the plates go down into it
float seam(vec2 p, vec2 size, float wide, inout vec2 bend) {
    vec2 in_ = (fract(p / size) - 0.5) * size, near = 0.5 * size - abs(in_);
    float soft = pixel + 0.0004;
    bend += sign(in_) * (1.0 - smoothstep(wide, wide + 0.007, near)) * (1.0 - smoothstep(0.002, 0.010, pixel));
    return (1.0 - smoothstep(wide, wide + soft, min(near.x, near.y))) * min(1.0, 1.6 * wide / soft);
}
float rivets(vec2 p, vec2 size, float apart, inout vec2 bend) {
    vec2 in_ = (fract(p / size) - 0.5) * size, near = 0.5 * size - abs(in_);
    vec2 on = near.x < near.y ? vec2(near.x - 0.018, (fract(p.y / apart) - 0.5) * apart) : vec2(near.y - 0.018, (fract(p.x / apart) - 0.5) * apart);
    float r = length(on), seen = 1.0 - smoothstep(0.0012, 0.0050, pixel);
    bend += (near.x < near.y ? vec2(-sign(in_.x) * on.x, on.y) : vec2(on.y, -sign(in_.y) * on.x)) / 0.005 * (1.0 - smoothstep(0.0045, 0.0055, r)) * 0.8 * seen;
    return (1.0 - smoothstep(0.0045, 0.0062, r)) * seen;
}
// Something from the sheet of signs. box: left, top, right, and bottom of it in the image, in parts of 2048 by 1024
void sign_(inout vec3 color, vec2 p, vec2 middle, vec2 half_, vec4 box, float worn) {
    vec2 q = (p - middle) / half_;
    vec2 uv = mix(box.xy, box.zw, clamp(vec2(q.x, -q.y) * 0.5 + 0.5, 0.0, 1.0)) / vec2(2048.0, 1024.0);
    vec4 mark = image(uv);
    color = mix(color, mark.rgb, mark.a * worn * step(max(abs(q.x), abs(q.y)), 0.995));
}

void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    vec3 flat_ = abs(normalize(at.normal));
    bool above = flat_.y > max(flat_.x, flat_.z);
    vec2 on = above ? p.zx : flat_.x > flat_.z ? p.zy : p.xy;
    vec3 u = above || flat_.x > flat_.z ? vec3(0, 0, 1) : vec3(1, 0, 0), v = above ? vec3(1, 0, 0) : vec3(0, 1, 0);
    pixel = length(fwidth(p)) * 0.7;
    vec2 bend = vec2(0.0);
    // Plates of some sizes, each a little different from the next
    vec2 large = vec2(1.15, 0.80), shifted = on + 0.31 * large;
    float one = random(floor(shifted / large));
    vec2 small = one > 0.62 ? large * vec2(0.5, 1.0) : one > 0.40 ? large * vec2(1.0, 0.5) : one > 0.25 ? large * 0.5 : large;
    float gap = seam(shifted, large, 0.0016, bend);
    gap = max(gap, seam(shifted, small, 0.0012, bend));
    float rivet = rivets(shifted, small, 0.046, bend);
    vec2 plate = floor(shifted / small);
    float tone = 0.93 + 0.10 * random(plate + 7.0);
    vec3 s1, s2;
    float large_noise = noise(p * 1.9, s1), fine = noise(p * 61.0, s2);
    vec3 color = vec3(0.56, 0.56, 0.54) * tone;
    color *= mix(vec3(1.0), vec3(1.02, 1.0, 0.955), random(plate + 31.0));
    // The stripe goes along the side and gets wider to the back
    float middle = 1.42 + 0.02 * p.z, half_ = 0.055 + 0.012 * max(0.0, p.z + 3.0);
    float chip = smoothstep(0.24, 0.31, 0.5 * noise(p * 23.0) + 0.3 * fine + 0.25 * noise(p * 6.0));
    float stripe = (1.0 - smoothstep(half_, half_ + 0.002 + pixel, abs(p.y - middle))) * step(flat_.y, 0.6) * step(abs(p.x), 2.3) * chip;
    color = mix(color, vec3(0.40, 0.075, 0.012) * tone, stripe);
    float second = (1.0 - smoothstep(0.006, 0.007 + pixel, abs(p.y - middle - half_ - 0.028))) * step(flat_.y, 0.6) * step(abs(p.x), 2.3) * chip;
    color = mix(color, vec3(0.03), second);
    // Signs on both sides. Words go from the left to the right on each
    if (flat_.x > 0.6) {
        float side = p.x < 0.0 ? 1.0 : -1.0;
        vec2 q = vec2(p.z * side, p.y);
        if (abs(p.x) > 2.6) {
            sign_(color, q, vec2(2.12 * side, 1.50), vec2(0.17, 0.040), vec4(8, 408, 1016, 652), chip);
            sign_(color, q, vec2(4.15 * side, 1.52), vec2(0.20, 0.060), vec4(396, 670, 1166, 1010), chip);
        } else {
            sign_(color, q, vec2(-0.37 * side, 2.72), vec2(0.17, 0.17), vec4(16, 666, 364, 1014), chip);
            sign_(color, q, vec2(-0.30 * side, 1.92), vec2(0.15, 0.036), vec4(1032, 408, 2040, 652), chip);
            sign_(color, q, vec2(-1.44 * side, 1.66), vec2(0.20, 0.060), vec4(396, 670, 1166, 1010), 0.8 * chip);
            sign_(color, q, vec2(2.35 * side, 2.60), vec2(0.62, 0.120), vec4(190, 20, 1870, 360), 0.92 * chip);
        }
    }
    // Dirt: what runs down from the seams, thin streaks that the air pulls back, and soot around the engines
    float below = exp(-fract(shifted.y / small.y) * 0.0 - (1.0 - fract(shifted.y / small.y)) * small.y * 9.0) * (above ? 0.0 : 1.0);
    float runs = below * smoothstep(0.50, 0.78, noise(vec3(p.x * 30.0, p.y * 1.5, p.z * 30.0)));
    float streak = smoothstep(0.55, 0.82, clouds(vec3(p.x * 13.0, p.y * 13.0, p.z * 0.45), 4)), spots = clouds(p * 4.0, 4);
    float dirt = 0.30 * runs + 0.24 * streak + 0.13 * smoothstep(0.45, 0.8, spots) + gap * 0.25;
    float soot = smoothstep(3.9, 5.1, p.z) * (0.30 + 0.5 * streak);
    color = mix(color, vec3(0.125, 0.100, 0.075), clamp(dirt, 0.0, 0.8));
    color = mix(color, vec3(0.030, 0.028, 0.027), clamp(soot, 0.0, 0.85));
    float rough = mix(0.40, 0.80, clamp(dirt * 1.6 + soot, 0.0, 1.0)) + 0.10 * (fine - 0.5);
    // Tiles against the heat, each from another day
    float low = 1.02 + 0.20 * smoothstep(-3.4, -4.8, p.z);
    float tiled = (1.0 - smoothstep(low, low + 0.003 + pixel, p.y)) * step(abs(p.x), 2.3);
    if (tiled > 0.0) {
        vec2 tile = flat_.y > 0.5 ? p.zx : flat_.x > flat_.z ? p.zy : p.xy, turn = vec2(0.0);
        float joint = seam(tile, vec2(0.16), 0.0020, turn), dark = random(floor(tile / 0.16)), other = random(floor(tile / 0.16) + 17.0);
        vec3 burned = mix(vec3(0.016, 0.016, 0.018), vec3(0.060, 0.056, 0.052), dark * dark) * (0.75 + 0.5 * spots);
        burned = mix(burned, vec3(0.17, 0.165, 0.155), step(0.965, other) * 0.7);
        color = mix(color, burned, tiled);
        rough = mix(rough, 0.55 + 0.35 * dark, tiled);
        gap = mix(gap, joint * 0.8, tiled);
        rivet *= 1.0 - tiled;
        bend = mix(bend, turn * 1.3 + 0.10 * (vec2(dark, other) - 0.5), tiled);
    }
    // Black paint in front of the window and around it, so that the sun does not blind the pilot
    float matt = step(p.z, -1.95) * step(abs(p.x), 1.42) * step(1.25, p.y);
    color = mix(color, vec3(0.016) * (0.8 + 0.4 * spots), matt);
    rough = mix(rough, 0.85, matt);
    // The plates are thin, and each is a little hollow or bent
    vec2 wave = (vec2(random(plate + 3.0), random(plate + 5.0)) - 0.5) * 0.020 + (fract(shifted / small) - 0.5) * 0.022;
    s.normal = normalize(s.normal + u * (bend.x * 0.34 + wave.x) + v * (bend.y * 0.34 + wave.y) - 0.012 * s2 * (1.0 - smoothstep(0.002, 0.006, pixel)));
    s.base_color.rgb = color * (1.0 - 0.80 * gap) * (1.0 - 0.18 * rivet);
    s.roughness = clamp(rough, 0.1, 1.0);
    s.metallic = 0.0;
}
