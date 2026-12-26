#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "water.glsl"
#include "water_color.glsl"

// What a camera sees that is below the surface. Drawn twice: first to take light away, and then to
// add the light of the water itself.

layout(push_constant) uniform Job {
    uint water;
    uint adds;
} job;

layout(set = 0, binding = 21) uniform texture2D depth_buffer;
layout(location = 0) out vec4 out_color;

void main() {
    const Water water = waters[job.water];
    // The place on the lens. It can be partly above the surface.
    const vec3 lens = world_position(gl_FragCoord.xy, 1.0);
    const vec3 local = transpose(mat3(water.place)) * (lens - water.place[3].xyz);
    if (any(greaterThan(abs(local.xz), water.half_size.xy))) discard;
    vec2 start = local.xz;
    vec3 offset = vec3(0.0);
    for (int i = 0; i < 3; ++i) {
        offset = wave_offset(water, job.water, start, 1.5 * water.grid.z, wave_offsets);
        start = local.xz - offset.xz;
    }
    // The surface hides what is too much.
    if (local.y > offset.y + 0.003) discard;

    const float depth = max(texelFetch(depth_buffer, ivec2(gl_FragCoord.xy), 0).r, 1e-6);
    const vec3 position = world_position(gl_FragCoord.xy, depth);
    const float way = min(distance(position, lens), 1e4);
    const vec3 left = exp(-way * water_extinction(water));
    if (job.adds == 0) {
        const float surface = water.place[3].y + offset.y;
        const float deep = max(surface - position.y, 0.0);
        out_color = vec4(left * mix(1.0, caustics(water, job.water, position, deep), 0.7), 1.0);
        return;
    }
    // It gets darker further down.
    const vec3 light = water.light.rgb + sky_light(sky_diffuse, vec3(0.0, 1.0, 0.0), 0.0);
    const float down = max(offset.y - local.y, 0.0);
    const vec3 view = normalize(position - lens);
    const float toward_sun = pow(clamp(dot(view, water.sun.xyz), 0.0, 1.0), 6.0);
    out_color = vec4(water.color_clarity.rgb * light * (1.0 + 2.0 * toward_sun) *
                         exp(-0.3 * down * water_extinction(water)) * (1.0 - left), 1.0);
}
