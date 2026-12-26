#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#define SURFACE_POSITION (frame.mirror.xyz + in_offset)
#include "frame.glsl"
layout(location = 5) in vec3 in_offset;
#include "surface.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "quick_shadow.glsl"

// Light on what a mirror sees. Simpler than for the picture itself, because it is small and curved.
layout(location = 0) out vec4 out_color;  // alpha is the distance

void main() {
    const MeshSurface mesh = read_surface();
    const Material material = materials[in_material];
    const uint kind = uint(material.transparency.z);
    if (kind == kCutout && mesh.base_color.a < material.transparency.y) discard;
    const vec3 position = frame.mirror.xyz + in_offset;
    const vec3 view = -normalize(in_offset);
    const vec3 diffuse_color = mesh.base_color.rgb * (1.0 - mesh.metallic);
    const Surface surface =
        Surface(mesh.normal, diffuse_color, mix(vec3(0.04), mesh.base_color.rgb, mesh.metallic),
                mesh.roughness);
    const float n_dot_v = clamp(dot(surface.normal, view), 1e-3, 1.0);
    const vec3 reflectance = specular_albedo(surface, n_dot_v);
    const vec3 mirrored = reflection_direction(surface.normal, view, surface.roughness);
    const ProbeLight nearby =
        probe_light(position, mesh.surface_normal, surface.normal, view, mirrored);
    const vec3 ambient =
        mix(sky_light(sky_diffuse, surface.normal, 0.0), nearby.diffuse, nearby.confidence);
    const vec3 reflected =
        sky_light(sky_reflection, mirrored, surface.roughness * (frame.sky.z - 1.0)) *
            mix(1.0, nearby.sky, nearby.confidence) +
        nearby.reflected * nearby.confidence;
    vec3 light = ambient * diffuse_color * (1.0 - reflectance) + reflected * reflectance;
    for (uint i = 0; i < frame.light_count; ++i) {
        vec3 to_light;
        const vec3 incoming = incoming_light(lights[i], position, to_light);
        const float n_dot_l = dot(surface.normal, to_light);
        if (n_dot_l <= 0.0 || incoming == vec3(0.0)) continue;
        const vec3 half_vector = normalize(to_light + view);
        const vec3 specular =
            ggx_specular(surface, n_dot_l, n_dot_v, clamp(dot(surface.normal, half_vector), 0.0, 1.0),
                         clamp(dot(to_light, half_vector), 0.0, 1.0));
        const float visible =
            quick_visibility(lights[i], position + mesh.surface_normal * 0.01 * length(in_offset));
        light += incoming * n_dot_l * visible * (diffuse_color / kPi + min(specular, vec3(50.0)));
    }
    out_color = vec4(min(light + mesh.emissive, vec3(60000.0)), length(in_offset));
}
