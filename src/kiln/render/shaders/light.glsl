// All light that reaches a surface, for both opaque and see-through ones.
#include "brdf.glsl"
#include "shadow_views.glsl"

const uint kDirectional = 0;
const uint kSpot = 2;

struct Light {
    vec4 position_range;
    vec4 direction_type;
    vec4 color;
    vec4 cone;    // cosines of the inner and outer angle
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

// Light arriving at a point, and the direction it comes from.
vec3 incoming_light(Light light, vec3 position, out vec3 to_light) {
    const uint type = uint(light.direction_type.w);
    if (type == kDirectional) {
        to_light = -light.direction_type.xyz;
        return light.color.rgb;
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
    return light.color.rgb * strength;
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

Surface make_surface(vec3 color, float metallic, float roughness, vec3 normal) {
    return Surface(normal, color * (1.0 - metallic), mix(vec3(0.04), color, metallic), roughness);
}

struct Lit {
    vec3 diffuse;
    vec3 specular;
    vec3 reflectance;  // share of all light that is reflected without entering the surface
};

// Screen_light is what screen-space reflections found, multiplied by how much of the reflection that
// is. Surface_normal is without the bumps of a normal map, which do not cast or receive shadows.
Lit light_surface(Surface surface, vec3 surface_normal, vec3 position, float visibility,
                  vec4 screen_light, vec2 pixel) {
    const vec3 view = normalize(frame.camera_position.xyz - position);
    const float n_dot_v = clamp(dot(surface.normal, view), 1e-4, 1.0);
    const vec3 specular_share = specular_albedo(surface, n_dot_v);
    const vec3 specular_scale =
        multiscatter_scale(surface.f0, specular_albedo_terms(surface.roughness, n_dot_v));

    const vec3 diffuse_share =
        (1.0 - specular_share) * eon_albedo(surface.diffuse_color, surface.roughness, n_dot_v);
    // Light probes know which part of the sky is visible, and what covers the rest.
    const vec3 mirrored = reflection_direction(surface.normal, view, surface.roughness);
    const ProbeLight nearby =
        probe_light(position, surface_normal, surface.normal, view, mirrored);
    const vec3 reflected = sky_light(sky_reflection, mirrored,
                                     surface.roughness * (frame.sky.z - 1.0)) *
                               mix(1.0, nearby.sky, nearby.confidence) +
                           nearby.reflected * nearby.confidence;
    const vec3 ambient =
        mix(sky_light(sky_diffuse, surface.normal, 0.0), nearby.diffuse, nearby.confidence);
    Lit lit;
    lit.reflectance = specular_share;
    lit.specular = specular_share *
                   (screen_light.rgb + reflected * (1.0 - screen_light.a) *
                                           specular_visibility(visibility, surface.roughness,
                                                               n_dot_v));
    lit.diffuse = ambient * diffuse_share *
                  bounced_visibility(visibility, surface.diffuse_color);

    for (uint i = 0; i < frame.light_count; ++i) {
        vec3 to_light;
        vec3 light = incoming_light(lights[i], position, to_light);
        const float n_dot_l = dot(surface.normal, to_light);
        if (n_dot_l <= 0.0 || dot(surface_normal, to_light) <= 0.0 || light == vec3(0.0)) continue;
        const vec4 shadow = lights[i].shadow;
        if (shadow.z > 0.0) {
            const bool directional = uint(lights[i].direction_type.w) == kDirectional;
            const vec3 light_position = lights[i].position_range.xyz;
            const ShadowReceiver receiver = ShadowReceiver(
                position, surface_normal, to_light, light_position,
                directional ? 0.0 : distance(light_position, position), uint(shadow.y),
                uint(shadow.z));
            light *= light_visibility(receiver, shadow.x, pixel);
        }
        const vec3 half_vector = normalize(to_light + view);
        const float n_dot_h = clamp(dot(surface.normal, half_vector), 0.0, 1.0);
        const float l_dot_h = clamp(dot(to_light, half_vector), 0.0, 1.0);
        const vec3 diffuse = eon_diffuse(surface.diffuse_color, surface.roughness, n_dot_l, n_dot_v,
                                         dot(to_light, view));
        light *= n_dot_l;
        lit.specular += light * specular_scale *
                        ggx_specular(surface, n_dot_l, n_dot_v, n_dot_h, l_dot_h);
        lit.diffuse += light * (1.0 - specular_share) * diffuse;
    }
    return lit;
}
