#version 460

struct Material {
    vec4 base_color_metallic;
    vec4 emissive_roughness;
};
layout(set = 0, binding = 2, std430) readonly buffer Materials { Material materials[]; };

layout(location = 0) in vec3 in_normal;
layout(location = 1) flat in uint in_material;

layout(location = 0) out vec4 out_albedo_metallic;
layout(location = 1) out vec4 out_normal_roughness;
layout(location = 2) out vec4 out_emissive;

void main() {
    const Material material = materials[in_material];
    out_albedo_metallic = material.base_color_metallic;
    out_normal_roughness = vec4(normalize(in_normal), material.emissive_roughness.w);
    out_emissive = vec4(material.emissive_roughness.rgb, 1.0);
}
