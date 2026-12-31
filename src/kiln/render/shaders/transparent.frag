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
#include "roughness.glsl"
float first_error() {
    return unpack_first_error(about_mesh() >> 1);
}
#include "light_surface.glsl"
#include "fog.glsl"
#include "under_water.glsl"
#include "refraction.glsl"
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
    Lit lit = light_surface(surface, mesh.surface_normal, position, 1.0, vec4(0.0),
                            gl_FragCoord.xy);
    const UnderWater water =
        under_water(position, sky_light(sky_diffuse, vec3(0.0, 1.0, 0.0), 0.0));
    lit.diffuse += mesh.base_color.rgb * (1.0 - mesh.metallic) * water.shines;
    const vec4 fog = fog_toward(position);
    const vec2 bending = materials[in_material].finish.xy;  // refractive index and thickness
    vec4 color;
    vec3 bent = vec3(0.0);
    if (glass && bending.x > 1.0) {
        const vec3 let_through =
            mix(vec3(1.0), mesh.base_color.rgb, opacity) * (1.0 - lit.reflectance);
        // What is behind is added when all surfaces are combined, without bending. This replaces it,
        // and keeps other see-through things that are in between.
        const float unbent = max(let_through.r, max(let_through.g, let_through.b));
        const vec3 straight = texelFetch(behind, ivec2(gl_FragCoord.xy), 0).rgb;
        const vec3 seen = light_through(surface, mesh.surface_normal, position, in_material,
                                        bending.x, bending.y, gradient_noise(gl_FragCoord.xy));
        bent = (is_behind_glass(gl_FragCoord.xy, gl_FragCoord.z) ? straight : seen) * let_through -
               straight * unbent;
        color = vec4(lit.specular + mesh.emissive, 1.0 - unbent);
    } else if (glass) {
        // What is reflected does not pass through.
        const float reflected = max(lit.reflectance.r, max(lit.reflectance.g, lit.reflectance.b));
        color = vec4(lit.diffuse * opacity + lit.specular + mesh.emissive,
                     mix(opacity, 1.0, reflected));
    } else {
        color = vec4(lit.diffuse + lit.specular + mesh.emissive, 1.0) * opacity;
    }

    color.rgb = (color.rgb * fog.a + fog.rgb * color.a) * water.left + water.before * color.a + bent;

    const uint index = atomicAdd(heads[0], 1) + 1;
    if (index >= fragments.length()) return;
    color = clamp(color, vec4(-65000.0), vec4(65000.0));
    fragments[index] =
        Fragment(uvec2(packHalf2x16(color.rg), packHalf2x16(color.ba)), gl_FragCoord.z,
                 atomicExchange(heads[head_index(gl_FragCoord.xy)], index));
}
