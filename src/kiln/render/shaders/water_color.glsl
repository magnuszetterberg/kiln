// How water changes light on its way. Include after water.glsl.

// The share of light that is lost per meter. Water keeps the light of its own color longest.
vec3 water_extinction(Water water) {
    const vec3 color = water.color_clarity.rgb;
    const float most = max(max(color.r, color.g), max(color.b, 1e-3));
    return 3.0 / water.color_clarity.w * mix(vec3(1.6), vec3(0.6), color / most);
}

// Waves collect light like lenses. Returns how much brighter the ground gets this deep.
float caustics(Water water, uint index, vec3 position, float deep) {
    if (dot(water.light.rgb, vec3(1.0)) <= 0.0) return 1.0;
    const vec3 sun = refract(-water.sun.xyz, vec3(0.0, 1.0, 0.0), 1.0 / 1.333);
    const vec3 entry = position - sun / min(sun.y, -0.2) * -deep;
    const vec2 place = (transpose(mat3(water.place)) * (entry - water.place[3].xyz)).xz;
    float curve = 0.0;
    for (uint size = 0; size < 3; ++size) {
        // The sun is a disk, which blurs small details at the ground.
        const float detail = 0.02 * deep + 0.01;
        const float level = log2(max(
            detail * float(textureSize(wave_offsets, 0).x) / water.tiles[size], 1.0));
        curve += textureLod(sampler2DArray(wave_offsets, wave_sampler),
                            vec3(on_wave_tile(water, size, place),
                                 float(index * kWaveSizes + size)), level).a;
    }
    const float focus = 1.0 / clamp(1.0 - 0.25 * deep * curve, 0.3, 4.0);
    return mix(1.0, focus, smoothstep(0.0, 0.1, deep) * exp(-deep / 8.0));
}
