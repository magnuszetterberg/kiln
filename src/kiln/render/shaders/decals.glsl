// Pictures that are projected onto surfaces. Include after surface.glsl.
#include "tiles.glsl"

struct Decal {
    vec4 to_box[3];  // rows of a matrix. Inside of the box, all coordinates are between -0.5 and 0.5
    vec4 fade;       // cosines of the angles where it starts to fade and where it is gone, opacity
    uvec4 material;
};
layout(set = 0, binding = 3, std430) readonly buffer Decals { Decal decals[]; };
layout(set = 0, binding = 4, std430) readonly buffer DecalSets { uint decal_sets[]; };

vec4 sample_decal(uint index, vec2 uv, vec2 dx, vec2 dy) {
    if (index == kNoTexture) return vec4(1.0);
    return textureGrad(sampler2D(textures[nonuniformEXT(index)], material_sampler), uv, dx, dy);
}

void add_decals(inout MeshSurface surface, vec3 position) {
    // Neighbors can be outside of the box, so the size of a pixel comes from the surface.
    const vec3 across = dFdx(position);
    const vec3 down = dFdy(position);
    const TileLookup lookup = find_tile(uint(frame.clock.z), gl_FragCoord.xy, position);
    for (uint word = 0; word < lookup.words; ++word) {
        uint bits = decal_sets[lookup.tile + word] & decal_sets[lookup.shell + word];
        for (; bits != 0; bits &= bits - 1) {
            const Decal decal = decals[word * 32 + findLSB(bits)];
            const vec4 place = vec4(position, 1.0);
            const vec3 box = vec3(dot(decal.to_box[0], place), dot(decal.to_box[1], place),
                                  dot(decal.to_box[2], place));
            if (any(greaterThan(abs(box), vec3(0.5)))) continue;
            const float facing = dot(normalize(decal.to_box[2].xyz), surface.surface_normal);
            // Near both ends of the box, it fades, so that it does not stop at a hard line.
            const float share = smoothstep(decal.fade.y, decal.fade.x, facing) * decal.fade.z *
                                smoothstep(0.5, 0.4, abs(box.z));
            if (share <= 0.0) continue;

            const Material material = materials[decal.material.x];
            const vec2 scale = vec2(material.scale.y, -material.scale.y);
            const vec2 uv = box.xy * scale + 0.5 * material.scale.y;
            const vec2 dx = scale * vec2(dot(decal.to_box[0].xyz, across),
                                         dot(decal.to_box[1].xyz, across));
            const vec2 dy = scale * vec2(dot(decal.to_box[0].xyz, down),
                                         dot(decal.to_box[1].xyz, down));
            const vec4 color = sample_decal(material.textures.x, uv, dx, dy) *
                               vec4(material.base_color_metallic.rgb, material.transparency.x);
            const float alpha = color.a * share;
            if (alpha <= 0.0) continue;
            const vec4 metallic_roughness = sample_decal(material.textures.y, uv, dx, dy);
            surface.base_color.rgb = mix(surface.base_color.rgb, color.rgb, alpha);
            surface.metallic = mix(surface.metallic,
                                   material.base_color_metallic.a * metallic_roughness.r, alpha);
            surface.roughness = mix(surface.roughness,
                                    material.emissive_roughness.w * metallic_roughness.g, alpha);
            surface.emissive = mix(surface.emissive,
                                   material.emissive_roughness.rgb *
                                       sample_decal(material.textures.w, uv, dx, dy).rgb,
                                   alpha);
            if (material.textures.z == kNoTexture) continue;
            // Its bumps are added to those that are there.
            const vec3 bump = (with_z(sample_decal(material.textures.z, uv, dx, dy)).xyz * 2.0 - 1.0) *
                              vec3(material.scale.xx, 1.0);
            const vec3 right = normalize(decal.to_box[0].xyz);
            const vec3 up = normalize(decal.to_box[1].xyz);
            surface.normal = normalize(surface.normal * max(mix(1.0, bump.z, alpha), 0.05) +
                                       (right * bump.x + up * bump.y) * alpha);
        }
    }
}
