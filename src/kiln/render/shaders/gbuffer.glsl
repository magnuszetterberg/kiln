#include "surface.glsl"
#include "directions.glsl"

layout(location = 0) out vec4 out_albedo_metallic;
layout(location = 1) out vec4 out_normal_roughness;
layout(location = 2) out vec4 out_emissive;
layout(location = 3) out vec2 out_surface_normal;

void write_surface(MeshSurface surface) {
    out_albedo_metallic = vec4(surface.base_color.rgb, surface.metallic);
    out_normal_roughness = vec4(surface.normal, surface.roughness);
    out_emissive = vec4(surface.emissive, 1.0);
    out_surface_normal = encode_direction(surface.surface_normal);
}
