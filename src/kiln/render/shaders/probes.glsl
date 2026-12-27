// Light that has bounced, read from the probes around a point (Majercik et al. 2019). Each probe
// knows how far it can see in every direction, so probes behind a wall do not count.
#include "probe_layout.glsl"

layout(set = 0, binding = 11) uniform texture2D probe_irradiance;
layout(set = 0, binding = 12) uniform texture2D probe_distance;
layout(set = 0, binding = 13) uniform texture2D probe_reflection;

const float kLeak = 0.2;

struct ProbeLight {
    vec3 diffuse;      // average light on the surface, including the sky
    vec3 reflected;    // blurry reflection of the surroundings, without the sky
    float sky;         // how much of the sky the reflection sees
    float confidence;  // 0 outside the probes, where the plain sky must be used
};

// Where a direction is on the tile of a probe.
vec2 on_tile(vec3 direction, int tile) {
    return (encode_direction(direction) * 0.5 + 0.5) * float(tile - 2) + 1.0;
}

vec4 read_probe(texture2D map, vec2 texel_size, uint probe, vec2 place, int tile) {
    const vec2 texel = vec2(probe_tile(probe, ivec2(tile))) + place;
    return textureLod(sampler2D(map, sky_sampler), texel * texel_size, 0.0);
}

// The light from one grid, multiplied by how much it knows about this place. The last one must know
// something wherever it reaches.
ProbeLight grid_light(uint grid, bool is_last, vec3 position, vec3 surface_normal, vec3 normal,
                      vec3 view, vec3 reflected) {
    ProbeLight light = ProbeLight(vec3(0.0), vec3(0.0), 0.0, 0.0);
    const vec4 origin = frame.probe_origin[grid];
    const uvec4 counts = frame.probe_counts[grid];
    const float spacing = origin.w;
    // Moved off the surface, so that a probe's view of the surface itself does not hide it.
    const vec3 lifted = position + (surface_normal * 0.2 + view * 0.8) * 0.225 * spacing;
    const vec3 last = vec3(counts.xyz - 1);
    const vec3 place = (lifted - origin.xyz) / spacing;
    const vec3 outside = max(max(-place, place - last), vec3(0.0));
    // Fades to what is around it between one and two cells outside.
    const float edge = clamp(2.0 - max(outside.x, max(outside.y, outside.z)), 0.0, 1.0);
    if (edge == 0.0) return light;
    const vec3 base = clamp(floor(place), vec3(0.0), last - 1.0);
    const vec3 between = clamp(place - base, 0.0, 1.0);

    const vec2 light_texel = 1.0 / vec2(textureSize(probe_irradiance, 0));
    const vec2 detail_texel = 1.0 / vec2(textureSize(probe_distance, 0));
    const vec2 toward_normal = on_tile(normal, kIrradianceTile);
    const vec2 toward_reflected = on_tile(reflected, kDetailTile);
    float total = 0.0;
    for (uint i = 0; i < 8; ++i) {
        const uvec3 corner = uvec3(i & 1, i >> 1 & 1, i >> 2 & 1);
        const uvec3 cell = uvec3(base) + corner;
        const uint probe = counts.w + cell.x + counts.x * (cell.y + counts.y * cell.z);
        const vec3 blend = mix(1.0 - between, between, vec3(corner));
        const float share_of_cell = blend.x * blend.y * blend.z;
        if (share_of_cell < 0.004) continue;
        const vec4 moved = probe_place(probe);
        if (moved.w == 0.0) continue;  // inside something solid
        const bool is_borrowed = moved.w >= 2.0;
        const uint source = is_borrowed ? uint(moved.w - 1.5) : probe;
        const vec3 probe_place = origin.xyz + vec3(cell) * spacing + moved.xyz;
        // Probes behind the surface matter less, but a hard limit would show as edges.
        const float facing = dot(normalize(probe_place - position), normal) * 0.5 + 0.5;
        float weight = facing * facing + 0.2;
        const vec3 offset = lifted - probe_place;
        const float gap = length(offset);
        // What another probe can see says nothing about this place.
        const vec2 seen =
            is_borrowed ? vec2(1e9)
                        : read_probe(probe_distance, detail_texel, probe,
                                     on_tile(offset / max(gap, 1e-4), kDetailTile), kDetailTile)
                              .rg;
        if (gap > seen.x) {
            // The largest share of the view that can reach this far (Chebyshev's inequality).
            const float variance = abs(seen.x * seen.x - seen.y);
            const float beyond = gap - seen.x;
            // Low shares are treated as none, or light would leak through walls.
            const float share =
                max(variance / (variance + beyond * beyond) - kLeak, 0.0) / (1.0 - kLeak);
            weight *= share * share * share;
        }
        // Small shares are mostly leaks. They only count where no probe has a good view.
        weight = max(weight, 0.02);
        if (weight < 0.2) weight *= weight * weight / 0.04;
        // Nothing may be left at the far side of the cell, or the light would jump to the next one.
        weight *= share_of_cell;

        const vec4 irradiance =
            read_probe(probe_irradiance, light_texel, source, toward_normal, kIrradianceTile);
        const vec4 reflection =
            read_probe(probe_reflection, detail_texel, source, toward_reflected, kDetailTile);
        light.diffuse += irradiance.rgb * weight;
        light.reflected += reflection.rgb * weight;
        light.sky += reflection.a * weight;
        total += weight;
    }
    // Dark without any probe, because the light of the sky would take many updates to fade from a
    // closed room.
    // Close to the side of a cell whose probes have no view, only the far side is left, and that
    // would change suddenly from one cell to the next.
    const float known = is_last ? edge : edge * smoothstep(0.0, 0.3, total);
    const float scale = known / max(total, 1e-6);
    return ProbeLight(light.diffuse * scale, light.reflected * scale, light.sky * scale, known);
}

ProbeLight probe_light(vec3 position, vec3 surface_normal, vec3 normal, vec3 view,
                       vec3 reflected) {
    ProbeLight light = ProbeLight(vec3(0.0), vec3(0.0), 0.0, 0.0);
    const uint grids = uint(frame.clock.w);
    // The finest grid counts first. The others fill in what is outside of it.
    for (uint grid = 0; grid < grids && light.confidence < 1.0; ++grid) {
        const ProbeLight more =
            grid_light(grid, grid + 1 == grids, position, surface_normal, normal, view, reflected);
        const float left = 1.0 - light.confidence;
        light.diffuse += more.diffuse * left;
        light.reflected += more.reflected * left;
        light.sky += more.sky * left;
        light.confidence += more.confidence * left;
    }
    if (light.confidence > 0.0) {
        light.diffuse /= light.confidence;
        light.reflected /= light.confidence;
        light.sky /= light.confidence;
    }
    return light;
}
