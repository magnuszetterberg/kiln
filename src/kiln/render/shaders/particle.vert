#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "quick_shadow.glsl"
#include "fog.glsl"
#include "under_water.glsl"
#include "sprites.glsl"

layout(location = 0) out vec2 out_place;  // from -1 to 1
layout(location = 1) flat out uint out_sprite;
layout(location = 2) out vec4 out_light;  // light from all sides, and distance to the camera
layout(location = 3) out vec3 out_sun;    // light from one side
layout(location = 4) flat out vec2 out_sun_side;
layout(location = 5) out vec4 out_fog;
layout(location = 6) out vec3 out_left;  // of its light, after the water in front of it

void main() {
    const vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1),
                                   vec2(-1, 1));
    const Sprite sprite = sprites[gl_InstanceIndex];
    const vec2 corner = corners[gl_VertexIndex];
    const vec3 right = frame.camera_right_occlusion_radius.xyz;
    const vec3 up = frame.camera_up_pixel_scale.xyz;
    const vec3 center = sprite.position_size.xyz;
    const float radius = 0.5 * sprite.position_size.w;
    const vec3 to_camera = normalize(frame.camera_position.xyz - center);

    vec3 position;
    const vec3 motion = sprite.motion_glow.xyz;
    if (dot(motion, motion) > 1e-8) {
        // A streak along its movement.
        const vec3 along = normalize(motion);
        const vec3 across = normalize(cross(along, to_camera) + right * 1e-4);
        position = center + across * corner.x * radius +
                   along * corner.y * (radius + 0.5 * length(motion));
    } else {
        const float turn = float(sprite.look.z) * 0.37;
        const vec2 turned = vec2(cos(turn) * corner.x - sin(turn) * corner.y,
                                 sin(turn) * corner.x + cos(turn) * corner.y);
        position = center + (right * turned.x + up * turned.y) * radius;
    }
    out_place = corner;
    out_sprite = gl_InstanceIndex;

    const ProbeLight nearby = probe_light(center, vec3(0, 1, 0), vec3(0, 1, 0), to_camera, to_camera);
    const vec3 sky = 0.5 * (sky_light(sky_diffuse, vec3(0, 1, 0), 0.0) +
                            sky_light(sky_diffuse, to_camera, 0.0));
    vec3 ambient = mix(sky * light_through_water(center), nearby.diffuse, nearby.confidence);
    out_sun = vec3(0.0);
    out_sun_side = vec2(0.0);
    for (uint i = 0; i < frame.light_count; ++i) {
        vec3 to_light;
        vec3 light = incoming_light(lights[i], position, to_light);
        if (light == vec3(0.0)) continue;
        light *= quick_visibility(lights[i], position) / kPi;
        if (uint(lights[i].direction_type.w) == kDirectional && out_sun == vec3(0.0)) {
            out_sun = light;
            out_sun_side = vec2(dot(to_light, right), dot(to_light, up));
        } else {
            ambient += 0.5 * light;
        }
    }
    const UnderWater water = under_water(center, sky_light(sky_diffuse, vec3(0, 1, 0), 0.0));
    out_light = vec4(ambient + water.shines, 0.0);
    out_left = water.left;
    out_fog = fog_toward(center);
    out_fog.rgb = out_fog.rgb * water.left + water.before;
    gl_Position = frame.view_projection * vec4(position, 1.0);
    out_light.w = gl_Position.w;
}
