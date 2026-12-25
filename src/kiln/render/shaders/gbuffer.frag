#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "directions.glsl"

const uint kNoTexture = 0xFFFFFFFFu;

struct Material {
    vec4 base_color_metallic;
    vec4 emissive_roughness;
    uvec4 textures;  // base color, metallic and roughness, normal, emissive
    vec4 scale;      // strength of the normal map, tiling
};
layout(set = 0, binding = 2, std430) readonly buffer Materials { Material materials[]; };
layout(set = 0, binding = 128) uniform sampler material_sampler;
layout(set = 1, binding = 0) uniform texture2D textures[];

layout(location = 0) in vec3 in_normal;
layout(location = 1) flat in uint in_material;
layout(location = 2) in vec4 in_tangent;
layout(location = 3) in vec2 in_uv;

layout(location = 0) out vec4 out_albedo_metallic;
layout(location = 1) out vec4 out_normal_roughness;
layout(location = 2) out vec4 out_emissive;
layout(location = 3) out vec2 out_surface_normal;

vec4 sample_texture(uint index, vec2 uv) {
    if (index == kNoTexture) return vec4(1.0);
    return texture(sampler2D(textures[nonuniformEXT(index)], material_sampler), uv);
}

// Seen from afar, bumps that are too small to see make a surface look rougher. Agreement is the
// length of the average of the directions within the pixel (Toksvig 2004).
float widen_roughness(float roughness, float agreement) {
    const float alpha = max(roughness * roughness, 0.002);
    const float power = 2.0 / (alpha * alpha) - 2.0;
    const float reduced = power * agreement / (agreement + power * (1.0 - agreement));
    return sqrt(sqrt(2.0 / (reduced + 2.0)));
}

void main() {
    const Material material = materials[in_material];
    const vec2 uv = in_uv * material.scale.y;
    const vec4 base_color = sample_texture(material.textures.x, uv);
    const vec4 metallic_roughness = sample_texture(material.textures.y, uv);
    const vec4 emissive = sample_texture(material.textures.w, uv);
    float roughness = material.emissive_roughness.w * metallic_roughness.g;

    const vec3 surface_normal = normalize(in_normal);
    vec3 normal = surface_normal;
    if (material.textures.z != kNoTexture && in_tangent.w != 0.0) {
        const vec4 bump = sample_texture(material.textures.z, uv);
        const vec3 direction =
            normalize((bump.xyz * 2.0 - 1.0) * vec3(material.scale.xx, 1.0));
        // The tangent and normal stay as interpolated, which is how normal maps are baked.
        const vec3 bitangent = cross(in_normal, in_tangent.xyz) * sign(in_tangent.w);
        normal = normalize(in_tangent.xyz * direction.x + bitangent * direction.y +
                           in_normal * direction.z);
        if (bump.a < 1.0) roughness = max(roughness, widen_roughness(roughness, bump.a));
    }
    out_albedo_metallic = vec4(material.base_color_metallic.rgb * base_color.rgb,
                               material.base_color_metallic.a * metallic_roughness.b);
    out_normal_roughness = vec4(normal, roughness);
    out_emissive = vec4(material.emissive_roughness.rgb * emissive.rgb, 1.0);
    out_surface_normal = encode_direction(surface_normal);
}
