#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
// Surfaces behind opaque ones must not be stored.
layout(early_fragment_tests) in;
#define AREA_LIGHTS
#include "frame.glsl"
#include "surface.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "light_surface.glsl"
#include "fog.glsl"
#include "fragments.glsl"

layout(set = 0, binding = 384, std430) buffer Heads { uint heads[]; };
layout(set = 0, binding = 385, std430) writeonly buffer Fragments { Fragment fragments[]; };

void main() {
    const MeshSurface mesh = read_surface();
    const bool glass = uint(materials[in_material].transparency.z) == kGlass;
    const float opacity = clamp(mesh.base_color.a, 0.0, 1.0);
    if (opacity == 0.0 && !glass) return;

    const Surface surface =
        make_surface(mesh.base_color.rgb, mesh.metallic, mesh.roughness, mesh.normal);
    const vec3 position = world_position(gl_FragCoord.xy, gl_FragCoord.z);
    const Lit lit = light_surface(surface, mesh.surface_normal, position, 1.0, vec4(0.0),
                                  gl_FragCoord.xy);
    vec4 color;
    if (glass) {
        // What is reflected does not pass through.
        const float reflected = max(lit.reflectance.r, max(lit.reflectance.g, lit.reflectance.b));
        color = vec4(lit.diffuse * opacity + lit.specular + mesh.emissive,
                     mix(opacity, 1.0, reflected));
    } else {
        color = vec4(lit.diffuse + lit.specular + mesh.emissive, 1.0) * opacity;
    }

    const vec4 fog = fog_toward(position);
    color.rgb = color.rgb * fog.a + fog.rgb * color.a;

    const uint index = atomicAdd(heads[0], 1) + 1;
    if (index >= fragments.length()) return;
    color = min(color, vec4(65000.0));
    fragments[index] =
        Fragment(uvec2(packHalf2x16(color.rg), packHalf2x16(color.ba)), gl_FragCoord.z,
                 atomicExchange(heads[head_index(gl_FragCoord.xy)], index));
}
