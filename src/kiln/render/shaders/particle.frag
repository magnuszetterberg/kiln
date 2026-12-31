#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#include "frame.glsl"
#include "material.glsl"
#include "sprites.glsl"

layout(set = 0, binding = 1) uniform texture2D scene_depth;

layout(location = 0) in vec2 in_place;
layout(location = 1) flat in uint in_sprite;
layout(location = 2) in vec4 in_light;
layout(location = 3) in vec3 in_sun;
layout(location = 4) flat in vec2 in_sun_side;
layout(location = 5) in vec4 in_fog;
layout(location = 6) in vec3 in_left;
layout(location = 0) out vec4 out_color;  // multiplied by its opacity

float hash(vec2 p) {
    const vec3 q = fract(vec3(p.xyx) * 0.1031);
    const float s = dot(q, q.yzx + 33.33);
    return fract((q.x + q.y + 2.0 * s) * (q.z + s));
}
float soft_noise(vec2 p) {
    const vec2 cell = floor(p);
    const vec2 f = p - cell;
    const vec2 t = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(cell), hash(cell + vec2(1, 0)), t.x),
               mix(hash(cell + vec2(0, 1)), hash(cell + vec2(1, 1)), t.x), t.y);
}

void main() {
    const Sprite sprite = sprites[in_sprite];
    const float distance2 = dot(in_place, in_place);
    float shape;
    vec3 color = sprite.color_opacity.rgb;
    float shade = 1.0;
    if (sprite.look.x == kImage) {
        const vec4 image =
            sample_texture(materials[sprite.look.y].textures.x, vec2(0.5, -0.5) * in_place + 0.5);
        color *= image.rgb;
        shape = image.a;
    } else if (sprite.look.x == kSpark) {
        shape = max(1.0 - distance2, 0.0);
        shape *= shape;
    } else {
        if (distance2 >= 1.0) discard;
        const vec2 place = in_place * 1.7 + vec2(sprite.look.z & 255u, sprite.look.z >> 8);
        const float cloud = 0.55 * soft_noise(place) + 0.3 * soft_noise(place * 2.3 + 7.0) +
                            0.15 * soft_noise(place * 5.1 + 3.0);
        const float edge = 1.0 - distance2;
        shape = smoothstep(0.15, 0.95, edge * (0.45 + 1.1 * cloud));
        // Lit like a ball, with lumps.
        const float turn = float(sprite.look.z) * 0.37;
        const vec2 side = vec2(cos(turn) * in_place.x - sin(turn) * in_place.y,
                               sin(turn) * in_place.x + cos(turn) * in_place.y);
        shade = clamp(0.65 + 0.55 * dot(side, in_sun_side) + 0.5 * (cloud - 0.5), 0.15, 1.4);
    }

    const float depth = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;
    const float behind = depth > 0.0
                             ? 1.0 / (depth * frame.depth_to_distance.x + frame.depth_to_distance.y)
                             : 1e9;
    // Fades where it would cut through something, and right in front of the camera.
    const float soft = max(0.35 * sprite.position_size.w, 0.02);
    const float visible = clamp((behind - in_light.w) / soft, 0.0, 1.0) *
                          clamp((in_light.w - 0.1) / soft, 0.0, 1.0);
    const float glow = sprite.motion_glow.w;
    const float share = shape * visible * clamp(sprite.color_opacity.a, 0.0, 1.0);
    if (share <= 0.001) discard;

    const vec3 lit = color * (in_light.rgb + in_sun * shade);
    // Things that glow add light, and hide little of what is behind them.
    const float hides = share / (1.0 + glow);
    out_color.rgb = (lit * hides + color * glow * share) * in_fog.a * in_left + in_fog.rgb * hides;
    out_color.a = hides;
}
