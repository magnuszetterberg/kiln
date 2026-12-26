// What is around the entity that has the mirror component. Include after light.glsl.
layout(set = 0, binding = 17) uniform textureCube mirror_map;  // alpha is the distance

const float kMirrorNothing = 1000.0;  // the distance of the sky

// Rgb is the light that a surface reflects, and a is how much this map has to say about it.
vec4 mirror_light(vec3 position, vec3 direction, float roughness) {
    if (frame.mirror.w <= 0.0) return vec4(0.0);
    const vec3 offset = position - frame.mirror.xyz;
    const float share = clamp((1.15 - length(offset) / frame.mirror.w) / 0.15, 0.0, 1.0);
    if (share == 0.0) return vec4(0.0);
    // The map was drawn from the middle, but the ray starts at the surface. Walks along the ray until
    // the map agrees that something is there (Szirmay-Kalos et al. 2005).
    float along = 0.0;
    vec3 toward = offset;
    for (int i = 0; i < 5; ++i) {
        const float seen =
            textureLod(samplerCube(mirror_map, sky_sampler), normalize(toward + direction * 1e-4), 0.0).a;
        along = max(along + (seen - length(toward)) * 0.9, 0.0);
        toward = offset + direction * min(along, kMirrorNothing);
    }
    const float size = float(textureSize(samplerCube(mirror_map, sky_sampler), 0).x);
    const float level = log2(max(roughness * roughness * size * 0.8, 1.0));
    return vec4(textureLod(samplerCube(mirror_map, sky_sampler), toward, level).rgb, share);
}
