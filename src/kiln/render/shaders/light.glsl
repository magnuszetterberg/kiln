// The lights of a scene, and light from the sky.
#include "brdf.glsl"
#include "shadow_views.glsl"
#include "under_water.glsl"

const uint kDirectional = 0;
const uint kSpot = 2;
const uint kArea = 3;

struct Light {
    vec4 position_range;
    vec4 direction_type;
    vec4 color;  // alpha: how many of the next lights are in the same place, see LightOrder
    vec4 cone;    // cosines of the inner and outer angle. z: 1 for the sun and the moon of a sky.
                  // w: see shadow_tiles.glsl
    vec4 side;    // of an area light: from the middle to the right edge, and half of its height
    vec4 shadow;  // size of the light, first shadow view, number of shadow views, view for light probes
};
layout(set = 0, binding = 3, std430) readonly buffer Lights { Light lights[]; };
layout(set = 0, binding = 4) uniform texture2DArray shadow_maps;
layout(set = 0, binding = 8) uniform textureCube sky_background;
layout(set = 0, binding = 9) uniform textureCube sky_reflection;
layout(set = 0, binding = 10) uniform textureCube sky_diffuse;
layout(set = 0, binding = 129) uniform samplerShadow shadow_sampler;
layout(set = 0, binding = 130) uniform sampler sky_sampler;

#include "shadows.glsl"
#include "probes.glsl"

layout(set = 0, binding = 29) uniform texture2D cloud_shade;

// Clouds are in front of the sun and the moon, but not of other lights.
float light_through_clouds(Light light, vec3 position) {
    if (light.cone.z <= 0.0 || frame.clouds.x <= 0.0) return 1.0;
    const vec3 to_light = -light.direction_type.xyz;
    const vec2 place = position.xz -
                       to_light.xz / max(to_light.y, 0.12) * (position.y - frame.cloud_shade.w);
    const vec2 off = (place - frame.cloud_shade.xy) / frame.cloud_shade.z;
    // Farther away, only the average is known.
    const float average = 1.0 - 0.6 * frame.clouds.x;
    const float known = 1.0 - smoothstep(0.75, 0.98, max(abs(off.x), abs(off.y)));
    if (known <= 0.0) return average;
    return mix(average, textureLod(sampler2D(cloud_shade, sky_sampler), off * 0.5 + 0.5, 0.0).r,
               known);
}

// Light arriving at a point, and the direction it comes from.
vec3 incoming_light(Light light, vec3 position, out vec3 to_light) {
    const uint type = uint(light.direction_type.w);
    if (type == kDirectional) {
        to_light = -light.direction_type.xyz;
        return light.color.rgb * light_through_clouds(light, position) *
               light_through_water(position);
    }
    const vec3 offset = light.position_range.xyz - position;
    const float distance2 = max(dot(offset, offset), 1e-4);
    to_light = offset / sqrt(distance2);
    // Inverse square, faded smoothly to zero at the light's range (Karis 2013).
    const float range2 = light.position_range.w * light.position_range.w;
    const float ratio = distance2 / range2;
    const float window = clamp(1.0 - ratio * ratio, 0.0, 1.0);
    float strength = window * window / distance2;
    if (type == kSpot) {
        const float angle = dot(-to_light, light.direction_type.xyz);
        const float fade = clamp((angle - light.cone.y) / max(light.cone.x - light.cone.y, 1e-4),
                                 0.0, 1.0);
        strength *= fade * fade;
    }
    // An area light looks smaller from the side. This holds from a few times its size away.
    if (type == kArea) strength *= max(dot(-to_light, light.direction_type.xyz), 0.0);
    return light.color.rgb * strength;
}

// The same for a light and all others that are in its place. Shadow gets the finest map that covers
// the point, and a size of the light that is closest to that of the brightest of them.
vec3 incoming_together(uint index, vec3 position, out vec3 to_light, out vec4 shadow) {
    vec3 color = incoming_light(lights[index], position, to_light);
    shadow = lights[index].shadow;
    const uint last = index + uint(lights[index].color.w);
    if (last == index) return color;
    float brightness = dot(color, vec3(1.0));
    float size = brightness * shadow.x;
    for (uint i = index + 1; i <= last; ++i) {
        const vec3 more = incoming_light(lights[i], position, to_light);
        const float share = dot(more, vec3(1.0));
        if (share <= 0.0) continue;
        if (brightness <= 0.0) shadow = lights[i].shadow;
        size += share * lights[i].shadow.x;
        brightness += share;
        color += more;
    }
    if (brightness > 0.0) shadow.x = size / brightness;
    return color;
}

// Light that bounces between nearby surfaces makes creases brighter than occlusion alone says. This
// fit assumes that the surroundings have the same color (Jimenez et al. 2016).
vec3 bounced_visibility(float visibility, vec3 color) {
    const vec3 a = 2.0404 * color - 0.3324;
    const vec3 b = -4.7951 * color + 0.6417;
    const vec3 c = 2.7552 * color + 0.6903;
    return max(vec3(visibility), ((visibility * a + b) * visibility + c) * visibility);
}

// Reflections see a narrower part of the surroundings (Lagarde and de Rousiers 2014).
float specular_visibility(float visibility, float roughness, float n_dot_v) {
    const float power = exp2(-16.0 * roughness - 1.0);
    return clamp(pow(n_dot_v + visibility, power) - 1.0 + visibility, 0.0, 1.0);
}

vec3 sky_light(textureCube map, vec3 direction, float level) {
    const vec3 turned = vec3(frame.sky.x * direction.x - frame.sky.y * direction.z, direction.y,
                             frame.sky.y * direction.x + frame.sky.x * direction.z);
    return frame.environment.rgb * textureLod(samplerCube(map, sky_sampler), turned, level).rgb;
}

// Rough surfaces reflect more from the side they face than a mirror would (Lagarde and de Rousiers
// 2014).
vec3 reflection_direction(vec3 normal, vec3 view, float roughness) {
    const float smoothness = 1.0 - roughness * roughness;
    const float mirror = smoothness * (sqrt(smoothness) + roughness * roughness);
    return mix(normal, reflect(-view, normal), mirror);
}
