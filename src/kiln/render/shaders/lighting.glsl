// Lights everything that is in the G-buffer.
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "light_surface.glsl"
#include "fog.glsl"

layout(set = 0, binding = 0) uniform texture2D albedo_metallic;
layout(set = 0, binding = 1) uniform texture2D normal_roughness;
layout(set = 0, binding = 2) uniform texture2D depth_buffer;
layout(set = 0, binding = 6) uniform texture2D occlusion;
layout(set = 0, binding = 7) uniform texture2D surface_normals;
layout(set = 0, binding = 14) uniform texture2D screen_reflections;

layout(set = 0, binding = 18) uniform texture2D light_shafts;

layout(location = 0) out vec4 out_radiance;

// Light from beams in the fog. They have half the size of the picture, so this leaves out those of
// neighbors at another distance.
vec3 shafts_before(float away) {
    if (frame.fog_shape.w <= 0.0) return vec3(0.0);
    const vec2 place = gl_FragCoord.xy * 0.5 - 0.5;
    const ivec2 first = ivec2(floor(place));
    const vec2 f = place - vec2(first);
    const ivec2 last = textureSize(light_shafts, 0) - 1;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 4; ++i) {
        const ivec2 corner = ivec2(i & 1, i >> 1);
        const vec4 light = texelFetch(light_shafts, clamp(first + corner, ivec2(0), last), 0);
        const vec2 near = mix(1.0 - f, f, vec2(corner));
        const float alike = 1.0 / (0.02 + abs(light.a - away) / min(light.a, away));
        sum += vec4(light.rgb, 1.0) * (near.x * near.y + 0.01) * alike;
    }
    return sum.rgb / sum.a;
}

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const float depth = texelFetch(depth_buffer, pixel, 0).r;
    if (depth == 0.0) {
        const vec3 direction = world_position(gl_FragCoord.xy, 0.5) - frame.camera_position.xyz;
        out_radiance = vec4(sky_light(sky_background, direction, 0.0) + shafts_before(1e4), 1.0);
        return;
    }
    const vec4 albedo = texelFetch(albedo_metallic, pixel, 0);
    const vec4 normal = texelFetch(normal_roughness, pixel, 0);
    const Surface surface =
        make_surface(albedo.rgb, albedo.a, normal.w, normalize(normal.xyz));
    const vec3 position = world_position(gl_FragCoord.xy, depth);
    const Lit lit = light_surface(
        surface, decode_direction(texelFetch(surface_normals, pixel, 0).rg), position,
        texelFetch(occlusion, pixel, 0).r, texelFetch(screen_reflections, pixel, 0),
        gl_FragCoord.xy);
    const vec4 fog = fog_toward(position);
    // Alpha also dims the light that the surface gives off, which is already in the target.
    out_radiance = vec4((lit.diffuse + lit.specular) * fog.a + fog.rgb +
                            shafts_before(distance(position, frame.camera_position.xyz)),
                        fog.a);
}
