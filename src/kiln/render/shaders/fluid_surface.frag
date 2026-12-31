#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
// Puts flowing water into the picture: what is seen through it, and the light that fluid_light.frag
// found.
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
float first_error() {
    return 0.0;
}
#include "light_surface.glsl"
#include "fog.glsl"
#include "refraction.glsl"
#include "under_water.glsl"
#include "fluid_surface.glsl"
#include "fluid_images.glsl"

layout(set = 0, binding = 34) uniform texture2D fluid_reflected;
layout(set = 0, binding = 35) uniform texture2D fluid_diffuse;
layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_velocity;

const float kIndex = 1.333;

struct Seen {
    vec4 shape;
    vec4 reflected;
    vec4 diffuse;
};

// A mix of the four places around a pixel, without those that belong to something behind it.
Seen look_up(vec2 pixel) {
    // Nearly everywhere, they belong together, and then the GPU can mix them by itself.
    const vec2 uv = pixel / frame.target_size;
    const vec4 around = textureGather(sampler2D(fluid_shape, sky_sampler), uv, 3);
    const float least = min(min(around.x, around.y), min(around.z, around.w));
    const float most = max(max(around.x, around.y), max(around.z, around.w));
    if (least > 0.0 && most < least + 3.0 * looks[0].more.x) {
        return Seen(textureLod(sampler2D(fluid_shape, sky_sampler), uv, 0.0),
                    textureLod(sampler2D(fluid_reflected, sky_sampler), uv, 0.0),
                    textureLod(sampler2D(fluid_diffuse, sky_sampler), uv, 0.0));
    }
    const vec2 at = 0.5 * pixel - 0.5;
    const ivec2 low = ivec2(floor(at));
    const vec2 share = at - vec2(low);
    const ivec2 last = textureSize(fluid_shape, 0) - 1;
    vec4 found[4];
    float nearest = 1e9;
    for (int i = 0; i < 4; ++i) {
        found[i] = texelFetch(fluid_shape, clamp(low + ivec2(i & 1, i >> 1), ivec2(0), last), 0);
        if (found[i].w > 0.0) nearest = min(nearest, found[i].w);
    }
    if (nearest > 1e8) return Seen(vec4(0.0), vec4(0.0), vec4(0.0));
    Seen sum = Seen(vec4(0.0), vec4(0.0), vec4(0.0));
    float weights = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (found[i].w <= 0.0 || found[i].w > nearest + 3.0 * looks[0].more.x) continue;
        const vec2 parts = mix(1.0 - share, share, vec2(i & 1, i >> 1));
        const float weight = parts.x * parts.y + 1e-4;
        const ivec2 place = clamp(low + ivec2(i & 1, i >> 1), ivec2(0), last);
        sum.shape += weight * found[i];
        sum.reflected += weight * texelFetch(fluid_reflected, place, 0);
        sum.diffuse += weight * texelFetch(fluid_diffuse, place, 0);
        weights += weight;
    }
    return Seen(sum.shape / weights, sum.reflected / weights, sum.diffuse / weights);
}

// Which water it is, if there are several.
FluidLook look_at(vec3 place) {
    const uint count = uint(looks[0].more.y);
    for (uint i = 0; i + 1 < count; ++i) {
        const vec3 inside = place - looks[i].corner_cell.xyz;
        if (all(greaterThan(inside, vec3(0.0))) &&
            all(lessThan(inside, looks[i].size_ahead.xyz))) {
            return looks[i];
        }
    }
    return looks[count - 1];
}

void main() {
    const vec2 uv = gl_FragCoord.xy / frame.target_size;
    const vec4 sums = textureLod(sampler2D(fluid_sums, sky_sampler), uv, 0.0);
    const float way = sums.x;
    // So thin that nobody would see it.
    if (way <= 0.02 * looks[0].more.x) discard;
    const Seen water = look_up(gl_FragCoord.xy);
    const float here = water.shape.w;
    if (here <= 0.0) discard;
    const vec3 position = frame.camera_position.xyz + toward_pixel(gl_FragCoord.xy) * here;
    const vec4 clip = frame.view_projection * vec4(position, 1.0);
    gl_FragDepth = clip.z / clip.w;
    const FluidLook look = look_at(position);
    const vec3 view = normalize(frame.camera_position.xyz - position);
    const float foam = water.diffuse.a;
    const vec3 normal = water_normal(water.shape.xyz, view, foam);

    // What is behind. Thin water hardly bends light, because it leaves on the other side.
    const vec3 straight = textureLod(sampler2D(behind, sky_sampler), uv, 0.0).rgb;
    vec3 seen = straight;
    const vec3 through = refract(-view, normal, 1.0 / kIndex);
    const vec3 place = on_screen(position + through * min(way, 1.0));
    const vec2 bent = clamp(place.xy, vec2(0.002), vec2(0.998));
    if (place.z > 0.0 && distance_behind(bent) > here) {
        seen = textureLod(sampler2D(behind, sky_sampler), bent, 0.0).rgb;
    }
    const vec3 color = look.color_clarity.rgb;
    const vec3 left = exp(-way * extinction_of(look.color_clarity));
    vec3 result = seen * left * (1.0 - water.reflected.a) + color * water.diffuse.rgb * (1.0 - left);
    result = mix(result, 0.85 * water.diffuse.rgb, foam) + water.reflected.rgb;
    const vec4 fog = fog_toward(position);
    // Where water is thinner than a drop, only a part of the pixel has some.
    const float covers = smoothstep(0.0, 0.6 * look.more.x, way);
    out_color = vec4(mix(straight, result * fog.a + fog.rgb, covers), 1.0);
    out_velocity = sums.zw / max(way, 1e-6);
}
