#include "frame.glsl"
#include "surface.glsl"
#include "directions.glsl"
#include "decals.glsl"

layout(location = 5) in vec3 in_previous;
layout(location = 0) out vec4 out_albedo_metallic;
layout(location = 1) out vec4 out_normal_roughness;
layout(location = 2) out vec4 out_emissive;
layout(location = 3) out vec2 out_surface_normal;
layout(location = 4) out vec2 out_velocity;  // since the last frame, as a share of the screen

void write_surface(MeshSurface surface) {
    // Meshes that show no decals have a side of 2 or -2.
    if (frame.clock.z > 0.0 && abs(in_side) < 1.5) {
        add_decals(surface, world_position(gl_FragCoord.xy, gl_FragCoord.z));
    }
    out_albedo_metallic = vec4(surface.base_color.rgb, surface.metallic);
    out_normal_roughness = vec4(surface.normal, surface.roughness);
    out_emissive = vec4(surface.emissive, 1.0);
    out_surface_normal = encode_direction(surface.surface_normal);
    const vec2 now = (gl_FragCoord.xy - frame.jitter.xy) / frame.target_size;
    out_velocity = now - (in_previous.xy / in_previous.z * vec2(0.5, -0.5) + 0.5);
}
