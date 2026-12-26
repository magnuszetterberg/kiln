#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "material.glsl"
#include "directions.glsl"

layout(location = 0) in vec3 in_normal;
layout(location = 1) flat in uint in_material;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec3 in_offset;

layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_normal;
layout(location = 2) out vec4 out_emissive;
layout(location = 3) out float out_distance;  // negative for the inside of a mesh

void main() {
    const Material material = materials[in_material];
    const vec4 color = sample_base_color(material, in_uv);
    if (uint(material.transparency.z) == kCutout && color.a < material.transparency.y) discard;
    vec3 normal = normalize(in_normal);
    float side = dot(normal, in_offset) > 0.0 ? -1.0 : 1.0;
    if (material.transparency.w > 0.0) {
        normal *= side;
        side = 1.0;
    }
    out_color = vec4(color.rgb * blurry_layers(material, in_uv), 1.0);
    out_normal = encode_direction(normal);
    out_emissive = vec4(material.emissive_roughness.rgb *
                            sample_texture(material.textures.w, in_uv * material.scale.y).rgb,
                        1.0);
    out_distance = max(length(in_offset), 1e-3) * side;
}
