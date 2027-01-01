// Plates with seams and screws, a stripe, black tiles below against the heat, and dirt where the air leaves it
float seam(vec2 p, vec2 size, float wide) {
    vec2 near = (0.5 - abs(fract(p / size) - 0.5)) * size;
    float soft = length(fwidth(p)) + 0.001;
    // From far away, a seam is a part of a pixel
    return (1.0 - smoothstep(wide, wide + soft, min(near.x, near.y))) * min(1.0, 2.5 * wide / soft);
}

void surface(inout Surface s, Place at) {
    vec3 p = at.local;
    vec3 flat_ = abs(normalize(cross(dFdx(p), dFdy(p)) + vec3(1e-9)));
    vec2 on = flat_.y > max(flat_.x, flat_.z) ? p.zx : flat_.x > flat_.z ? p.zy : p.xy;
    float pixel = length(fwidth(p));
    // Plates of two sizes, each a little different from the next
    vec2 large = vec2(1.15, 0.80), place = floor(on / large + 0.31);
    float one = random(place);
    vec2 small = one > 0.55 ? large * vec2(0.5, 1.0) : one > 0.3 ? large * vec2(1.0, 0.5) : large;
    float gap = max(seam(on + 0.31 * large, large, 0.004), seam(on + 0.31 * large, small, 0.0025));
    float tone = 0.90 + 0.13 * random(floor(on / small + 0.31 * large / small) + 7.0);
    vec2 screws = abs(fract((on + 0.31 * large) / small * vec2(9.0, 7.0)) - 0.5);
    vec2 edge = (0.5 - abs(fract((on + 0.31 * large) / small) - 0.5)) * small;
    float screw = (1.0 - smoothstep(0.10, 0.16, length(screws))) * step(min(edge.x, edge.y), 0.05) * step(0.012, min(edge.x, edge.y)) * (1.0 - smoothstep(0.004, 0.015, pixel));
    vec3 color = s.base_color.rgb * tone;
    // The stripe goes along the side and gets wider to the back
    float middle = 1.42 + 0.02 * p.z, half_ = 0.055 + 0.012 * max(0.0, p.z + 3.0);
    float stripe = (1.0 - smoothstep(half_, half_ + 0.004 + pixel, abs(p.y - middle))) * step(flat_.y, 0.6) * step(abs(p.x), 2.3);
    color = mix(color, vec3(0.42, 0.085, 0.012) * tone, stripe);
    // Dirt: streaks that the air pulls back, and some of everything in the corners
    float streak = clouds(vec3(p.x * 5.0, p.y * 5.0, p.z * 0.55), 4), spots = clouds(p * 3.0, 4);
    float dirt = smoothstep(0.50, 0.80, streak) * 0.35 + smoothstep(0.55, 0.85, spots) * 0.20;
    dirt += smoothstep(2.6, 5.0, p.z) * 0.35 * streak + gap * 0.3;
    color = mix(color, vec3(0.10, 0.085, 0.07), clamp(dirt, 0.0, 0.8));
    float rough = mix(0.42, 0.75, clamp(dirt * 1.5, 0.0, 1.0));
    // Tiles
    float low = 1.02 + 0.05 * smoothstep(-3.4, -4.8, p.z) * 4.0;
    float tiled = (1.0 - smoothstep(low, low + 0.006 + pixel, p.y)) * step(abs(p.x), 2.3);
    vec2 tile = flat_.y > 0.3 ? p.zx : p.zy;
    float joint = seam(tile, vec2(0.16), 0.0025), dark = random(floor(tile / 0.16));
    color = mix(color, vec3(0.018, 0.018, 0.020) * (0.7 + 0.9 * dark) + 0.02 * spots, tiled);
    rough = mix(rough, 0.55 + 0.3 * dark, tiled);
    gap = mix(gap, joint * 0.7, tiled);
    // Black paint in front of the window and around it, so that the sun does not blind the pilot
    float matt = step(p.z, -1.95) * step(abs(p.x), 1.42) * step(1.25, p.y);
    color = mix(color, vec3(0.016), matt);
    rough = mix(rough, 0.9, matt);
    s.base_color.rgb = color * (1.0 - 0.8 * gap) * (1.0 - 0.45 * screw * (1.0 - tiled));
    s.roughness = rough;
    s.metallic = 0.0;
}
