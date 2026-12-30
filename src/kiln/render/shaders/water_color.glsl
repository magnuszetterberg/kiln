// How water changes light on its way. Include after water.glsl.

// The share of light that is lost per meter. Water keeps the light of its own color longest.
vec3 water_extinction(Water water) {
    const vec3 color = water.color_clarity.rgb;
    const float most = max(max(color.r, color.g), max(color.b, 1e-3));
    return 3.0 / water.color_clarity.w * mix(vec3(1.6), vec3(0.6), color / most);
}

// The slope of the waves at a place, without details smaller than this many meters.
vec2 slope_for_light(Water water, uint index, vec2 place, float detail) {
    vec2 slope = vec2(0.0);
    const float texels = float(textureSize(wave_slopes, 0).x);
    for (uint size = 0; size < 3; ++size) {
        const float level = log2(max(detail * texels / water.tiles[size], 1.0));
        slope += textureLod(sampler2DArray(wave_slopes, wave_sampler),
                            vec3(on_wave_tile(water, size, place), float(index * kWaveSizes + size)),
                            level).xy;
    }
    return slope;
}

// Waves collect light like lenses. Returns how much brighter the ground gets this deep.
// Light that enters at a place lands beside the straight way, by the slope of the wave there times the
// depth. So this first looks for the place whose light lands here, and then how much closer together
// light from its neighbors gets on the way. Where they cross are the bright lines of a net.
vec3 caustics(Water water, uint index, vec3 position, float deep) {
    if (dot(water.light.rgb, vec3(1.0)) <= 0.0 || deep <= 0.0) return vec3(1.0);
    const vec3 sun = refract(-water.sun.xyz, vec3(0.0, 1.0, 0.0), 1.0 / 1.333);
    const vec3 straight = position - sun / min(sun.y, -0.2) * -deep;
    const vec2 lands = (transpose(mat3(water.place)) * (straight - water.place[3].xyz)).xz;
    const float bends = 0.25 * deep;
    // The sun is a disk, and water is never quite clear. Both blur small details.
    const float detail = 0.018 * deep + 0.02;
    vec2 enters = lands;
    vec2 slope = vec2(0.0);
    for (int i = 0; i < 3; ++i) {
        slope = slope_for_light(water, index, enters, detail);
        // Half of the way each time, or it jumps back and forth between two places.
        enters = mix(enters, lands - bends * slope, i == 0 ? 1.0 : 0.5);
    }
    slope = slope_for_light(water, index, enters, detail);
    const vec2 along = (slope_for_light(water, index, enters + vec2(detail, 0.0), detail) - slope) / detail;
    const vec2 aside = (slope_for_light(water, index, enters + vec2(0.0, detail), detail) - slope) / detail;
    // Blue light bends more than red.
    const vec3 by_color = bends * vec3(0.96, 1.0, 1.05);
    const vec3 squeezed = (1.0 + by_color * along.x) * (1.0 + by_color * aside.y) -
                          by_color * by_color * along.y * aside.x;
    const vec3 focus = 1.0 / sqrt(squeezed * squeezed + 0.03);
    // Most of the ground is darker than without waves, because the lines have its light.
    const vec3 light = min(0.35 + 0.62 * focus, vec3(4.5));
    return mix(vec3(1.0), light, smoothstep(0.0, 0.3, deep) * exp(-deep / 25.0));
}
