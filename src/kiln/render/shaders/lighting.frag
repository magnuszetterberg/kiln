#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"

layout(set = 0, binding = 0) uniform texture2D albedo_metallic;
layout(set = 0, binding = 1) uniform texture2D normal_roughness;
layout(set = 0, binding = 2) uniform texture2D depth_buffer;
layout(set = 0, binding = 6) uniform texture2D occlusion;
layout(set = 0, binding = 7) uniform texture2D surface_normals;

layout(location = 0) out vec4 out_radiance;

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
    if (depth == 0.0) {
        const vec3 direction = world_position(gl_FragCoord.xy, 0.5) - frame.camera_position.xyz;
        out_radiance = vec4(sky_light(sky_background, direction, 0.0), 0.0);
        return;
    }
    const vec4 albedo = texelFetch(albedo_metallic, pixel, 0);
    const vec4 normal = texelFetch(normal_roughness, pixel, 0);
    const Surface surface =
        make_surface(albedo.rgb, albedo.a, normal.w, normalize(normal.xyz));
    const Lit lit = light_surface(surface, decode_direction(texelFetch(surface_normals, pixel, 0).rg),
                                  world_position(gl_FragCoord.xy, depth),
                                  texelFetch(occlusion, pixel, 0).r, gl_FragCoord.xy);
    out_radiance = vec4(lit.diffuse + lit.specular, 0.0);
}
