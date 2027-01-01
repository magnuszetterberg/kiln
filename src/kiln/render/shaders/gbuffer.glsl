#include "frame.glsl"
#include "surface.glsl"
#include "directions.glsl"
#include "decals.glsl"
#include "roughness.glsl"
#ifdef RICH
#include "finish.glsl"
layout(location = 5) out vec4 out_finish;
#endif

layout(location = 5) in vec3 in_previous;
layout(location = 0) out vec4 out_albedo_metallic;
layout(location = 1) out vec4 out_normal_roughness;
layout(location = 2) out vec4 out_emissive;
layout(location = 3) out vec2 out_surface_normal;
layout(location = 4) out vec2 out_velocity;  // since the last frame, as a share of the screen

void write_surface(MeshSurface surface) {
    if (frame.clock.z > 0.0 && (about_mesh() & 1u) == 0) {
        add_decals(surface, world_position(gl_FragCoord.xy, gl_FragCoord.z));
    }
#ifdef RICH
    const Material material = materials[in_material];
    Finish finish = Finish(uint(material.finish.x), material.finish.y, material.finish.z,
                           material.finish.w);
    if (finish.kind == kClearCoat) {
        // Reflections on the screen follow the upper layer, so it takes the place of the lower one.
        finish.detail = surface.roughness;
        surface.roughness = mix(surface.roughness, material.finish.z, finish.strength);
    } else if (finish.kind == kBrushed) {
        const vec3 along = in_tangent.w != 0.0 ? in_tangent.xyz : any_tangent(surface.normal);
        finish.detail = encode_scratches(along - surface.normal * dot(along, surface.normal),
                                         surface.normal);
    } else if (finish.kind == kLeaf) {
        finish.detail *= clamp(surface.shine, 0.0, 1.0);
    }
    out_finish = encode_finish(finish);
#endif
    out_albedo_metallic = vec4(surface.base_color.rgb, surface.metallic);
    out_normal_roughness =
        vec4(surface.normal, pack_roughness(surface.roughness, about_mesh() >> 1));
    out_emissive = vec4(surface.emissive, 1.0);
    out_surface_normal = encode_direction(surface.surface_normal);
    const vec2 now = (gl_FragCoord.xy - frame.jitter.xy) / frame.target_size;
    out_velocity = now - (in_previous.xy / in_previous.z * vec2(0.5, -0.5) + 0.5);
}
