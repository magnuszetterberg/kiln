// What the surface of water reflects of the picture. Include after refraction.glsl. Alpha is how
// sure that is.
vec4 reflected_on_screen(vec3 position, vec3 direction, float roughness, float noise) {
#ifndef MIRROR_STEPS
#define MIRROR_STEPS 14
#endif
    const int kSteps = MIRROR_STEPS;
    const vec4 first = frame.view_projection * vec4(position, 1.0);
    const vec4 change = frame.view_projection * vec4(direction, 0.0);
    const float start = first.w;
    // Each step is this much longer than the one before. The noise hides them.
    const float growth = 1.35 + 0.4 * noise;
    float along = 0.03 * start;
    float before = 0.0;
    vec2 hit_uv = vec2(0.0);
    float wide = 0.0;
    int i = 0;
    while (true) {
        // All pixels take their steps first, and then look for the exact place. The GPU works on
        // many
        // at once, and would do the second part again for each step at which one of them needs it.
        bool is_behind = false;
        for (; i < kSteps; ++i) {
            const vec4 clip = first + change * along;
            const vec2 uv = clip.xy / clip.w * vec2(0.5, -0.5) + 0.5;
            if (clip.w <= 0.0 || any(greaterThan(abs(uv - 0.5), vec2(0.5)))) break;
            const float there = distance_behind(uv);
            is_behind = clip.w > there && there > 0.98 * start;
            if (is_behind) break;
            before = along;
            along *= growth;
        }
        if (!is_behind) return vec4(0.0);
        // Halving finds the place where the way goes in.
        float near = before;
        float far = along;
        for (int step = 0; step < 5; ++step) {
            const float middle = 0.5 * (near + far);
            const vec4 seen = first + change * middle;
            const vec2 seen_uv = seen.xy / seen.w * vec2(0.5, -0.5) + 0.5;
            if (seen.w > distance_behind(seen_uv)) {
                far = middle;
            } else {
                near = middle;
            }
        }
        const vec4 hit = first + change * far;
        hit_uv = hit.xy / hit.w * vec2(0.5, -0.5) + 0.5;
        wide = roughness * roughness * far * frame.camera_up_pixel_scale.w / hit.w;
        // Not if it only went past behind something.
        if (hit.w - distance_behind(hit_uv) < 0.03 * hit.w + 0.05) break;
        before = along;
        along *= growth;
        ++i;
    }
    const vec2 edge = min(hit_uv, 1.0 - hit_uv);
    const float sure = smoothstep(0.0, 0.08, min(edge.x, edge.y)) *
                       (1.0 - smoothstep(0.35, 0.6, roughness));
#ifdef SHARP_MIRROR
    const float level = 0.0;
#else
    const float level = log2(max(wide, 1.0));
#endif
    return vec4(textureLod(sampler2D(behind, sky_sampler), hit_uv, level).rgb, 1.0) * sure;
}
