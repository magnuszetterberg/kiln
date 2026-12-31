#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "water.glsl"
#include "water_color.glsl"

// What a camera sees that is below the surface. Drawn twice: first to take light away, and then to
// add the light of the water itself, which also shines on everything in it.

layout(push_constant) uniform Job {
    uint water;
    uint adds;
} job;

layout(set = 0, binding = 21) uniform texture2D depth_buffer;
layout(set = 0, binding = 25) uniform texture2D albedo_metallic;
layout(set = 0, binding = 26) uniform texture2D occlusion;
layout(set = 0, binding = 27) uniform texture2D normal_roughness;
layout(location = 0) out vec4 out_color;

void main() {
    const Water water = waters[job.water];
    // The place on the lens. It can be partly above the surface.
    const vec3 lens = world_position(gl_FragCoord.xy, 1.0);
    const vec3 local = transpose(mat3(water.place)) * (lens - water.place[3].xyz);
    if (any(greaterThan(abs(local.xz), water.half_size.xy))) discard;
    vec2 start = local.xz;
    vec3 offset = vec3(0.0);
    // Waves do not reach far below the surface, so a camera down there need not look for them.
    const float near_waves =
        1.0 - smoothstep(4.0 * water.half_size.z, 5.0 * water.half_size.z, -local.y - 0.1);
    for (int i = 0; i < 3 && near_waves > 0.0; ++i) {
        offset = wave_offset(water, job.water, start, 1.5 * water.grid.z, wave_offsets);
        start = local.xz - offset.xz;
    }
    offset *= near_waves;
    // The surface hides what is too much.
    if (local.y > offset.y + 0.003) discard;

    const float depth = max(texelFetch(depth_buffer, ivec2(gl_FragCoord.xy), 0).r, 1e-6);
    const vec3 position = world_position(gl_FragCoord.xy, depth);
    const float way = min(distance(position, lens), 1e4);
    const vec3 left = exp(-way * water_extinction(water));
    if (job.adds == 0) {
        const float surface = water.place[3].y + offset.y;
        const float deep = max(surface - position.y, 0.0);
        vec3 stays = left;
        // Nothing can be seen through this much water, and most of a picture is often far away.
        if (max(stays.r, max(stays.g, stays.b)) > kHidden) {
            stays *= caustics(water, job.water, position, deep);
        }
        out_color = vec4(stays, 1.0);
        return;
    }
    // It gets darker further down.
    const vec3 light = water.light.rgb + sky_light(sky_diffuse, vec3(0.0, 1.0, 0.0), 0.0);
    const vec3 glow = water.color_clarity.rgb * light;
    const vec3 lost = kLostOnTheWayDown * water_extinction(water);
    const float down = max(offset.y - local.y, 0.0);
    const vec3 view = normalize(position - lens);
    const float toward_sun = pow(clamp(dot(view, water.sun.xyz), 0.0, 1.0), 6.0);
    vec3 color = glow * (1.0 + 2.0 * toward_sun) * exp(-down * lost) * (1.0 - left);
    // Water glows in all directions, so nothing in it has a black shadow.
    const float deep = water.place[3].y + offset.y - position.y;
    const vec3 normal = texelFetch(normal_roughness, ivec2(gl_FragCoord.xy), 0).xyz;
    // The sky and the surface of the water have no normal here.
    if (deep > 0.0 && dot(normal, normal) > 0.25) {
        const vec4 surface = texelFetch(albedo_metallic, ivec2(gl_FragCoord.xy), 0);
        const vec3 own = surface.rgb * (1.0 - surface.a);
        const float open = texelFetch(occlusion, ivec2(gl_FragCoord.xy), 0).r;
        // Most of it comes from above, because light gets lost on the way down.
        const float above = mix(0.3, 1.7, 0.5 + 0.5 * normalize(normal).y);
        color += own * bounced_visibility(open, own) * above * glow * exp(-deep * lost) * left;
    }
    out_color = vec4(color, 1.0);
}
