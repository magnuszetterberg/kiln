// What a mesh looks like at one pixel, from the outputs of gbuffer.vert.
#include "material.glsl"

layout(location = 0) in vec3 in_normal;
layout(location = 1) flat in uint in_material;
layout(location = 2) in vec4 in_tangent;
layout(location = 3) in vec2 in_uv;
layout(location = 4) flat in float in_side;

struct MeshSurface {
    vec4 base_color;
    float metallic;
    float roughness;
    vec3 emissive;
    vec3 normal;
    vec3 surface_normal;  // without the bumps of a normal map
};

// Seen from afar, bumps that are too small to see make a surface look rougher. Agreement is the
// length of the average of the directions within the pixel (Toksvig 2004).
float widen_roughness(float roughness, float agreement) {
    const float alpha = max(roughness * roughness, 0.002);
    const float power = 2.0 / (alpha * alpha) - 2.0;
    const float reduced = power * agreement / (agreement + power * (1.0 - agreement));
    return sqrt(sqrt(2.0 / (reduced + 2.0)));
}

MeshSurface read_surface() {
    const Material material = materials[in_material];
    const vec2 uv = in_uv * material.scale.y;
    const vec4 metallic_roughness = sample_texture(material.textures.y, uv);
    MeshSurface surface;
    surface.base_color = sample_base_color(material, in_uv);
    surface.metallic = material.base_color_metallic.a * metallic_roughness.b;
    surface.roughness = material.emissive_roughness.w * metallic_roughness.g;
    surface.emissive =
        material.emissive_roughness.rgb * sample_texture(material.textures.w, uv).rgb;
    surface.surface_normal = normalize(in_normal);
    surface.normal = surface.surface_normal;
    if (material.textures.z != kNoTexture && in_tangent.w != 0.0) {
        const vec4 bump = sample_texture(material.textures.z, uv);
        const vec3 direction = normalize((bump.xyz * 2.0 - 1.0) * vec3(material.scale.xx, 1.0));
        // The tangent and normal stay as interpolated, which is how normal maps are baked.
        const vec3 bitangent = cross(in_normal, in_tangent.xyz) * sign(in_tangent.w);
        surface.normal = normalize(in_tangent.xyz * direction.x + bitangent * direction.y +
                                   in_normal * direction.z);
        if (bump.a < 1.0) {
            surface.roughness = max(surface.roughness, widen_roughness(surface.roughness, bump.a));
        }
    }
    // The back of a surface that is visible from both sides faces the other way.
    if (material.transparency.w > 0.0 && gl_FrontFacing != (in_side > 0.0)) {
        surface.normal = -surface.normal;
        surface.surface_normal = -surface.surface_normal;
    }
    return surface;
}
