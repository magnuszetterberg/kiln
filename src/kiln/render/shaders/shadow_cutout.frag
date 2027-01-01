#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "frame.glsl"
#include "material.glsl"
#include "noise.glsl"

layout(location = 0) in vec2 in_uv;
layout(location = 1) flat in uint in_material;
#ifdef CUSTOM_SURFACE
layout(location = 2) in vec3 in_normal;
layout(location = 3) in vec3 in_position;
#include "custom_surface.glsl"
#endif

void main() {
    const Material material = materials[in_material];
    // Solid things only come here if they dissolve, and they do that for the camera alone.
    if (uint(material.transparency.z) == 0) return;
    vec4 color = sample_base_color(material, in_uv);
#ifdef CUSTOM_SURFACE
    const vec3 normal = normalize(in_normal);
    MeshSurface surface =
        MeshSurface(color, material.base_color_metallic.a, material.emissive_roughness.w,
                    material.emissive_roughness.rgb, normal, normal, 1.0);
    change_surface(surface, in_position, in_uv);
    color = surface.base_color;
#endif
    const float opacity = color.a;
    // See-through surfaces fill only a part of the texels. Soft shadows average many of them, so
    // the shadow gets as dark as the surface is opaque.
    const float limit = uint(material.transparency.z) == kCutout ? material.transparency.y
                                                                 : gradient_noise(gl_FragCoord.xy);
    if (opacity <= limit) discard;
}
