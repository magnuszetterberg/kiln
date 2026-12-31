// All light that reaches a surface, for both opaque and see-through ones. Include after light.glsl.
#include "light_grid.glsl"
#include "mirror.glsl"

// See area_light_table.inc.
layout(set = 0, binding = 16, std430) readonly buffer AreaLightTable { vec4 area_light_table[]; };

Surface make_surface(vec3 color, float metallic, float roughness, vec3 normal) {
    return Surface(normal, color * (1.0 - metallic), mix(vec3(0.04), color, metallic), roughness);
}

#ifdef AREA_LIGHTS
// The part of the integral over a rectangle that belongs to one edge (Heitz et al. 2016).
float edge_share(vec3 a, vec3 b) {
    a = normalize(a);
    b = normalize(b);
    const vec3 across = cross(a, b);
    const float sine = length(across);
    return across.z * (sine > 1e-5 ? atan(sine, dot(a, b)) / sine : 1.0);
}

// The share of a cosine lobe around Z that a rectangle covers, as seen from the origin. Arrays
// would make this much slower on integrated GPUs.
float covered_share(mat3 turn, vec3 middle, vec3 side, vec3 up) {
    middle = turn * middle;
    side = turn * side;
    up = turn * up;
    float sum = 0.0;
    // Where the outline goes below the horizon, and where it comes back.
    vec3 leave = vec3(0.0);
    vec3 enter = vec3(0.0);
    bool cut = false;
    vec3 a = middle - side - up;
    for (uint i = 0; i < 4; ++i) {
        const vec3 b = middle + (i < 2 ? side : -side) + (i == 1 || i == 2 ? up : -up);
        if (a.z >= 0.0 && b.z >= 0.0) {
            sum += edge_share(a, b);
        } else if (a.z >= 0.0 || b.z >= 0.0) {
            const vec3 crossing = mix(a, b, a.z / (a.z - b.z));
            cut = true;
            if (a.z >= 0.0) {
                sum += edge_share(a, crossing);
                leave = crossing;
            } else {
                sum += edge_share(crossing, b);
                enter = crossing;
            }
        }
        a = b;
    }
    if (cut) sum += edge_share(leave, enter);
    return abs(sum) / (2.0 * kPi);
}

// Turns directions so that the reflection of this surface becomes a cosine lobe around Z.
mat3 reflection_lobe(Surface surface, float n_dot_v, vec3 view) {
    const float last = 31.0;  // the table has 32 rows and columns
    const vec2 place = clamp(vec2(sqrt(1.0 - n_dot_v), surface.roughness), 0.0, 1.0) * last;
    const ivec2 low = ivec2(min(place, last - 1.0));
    const vec2 share = place - vec2(low);
    const int first = low.y * 32 + low.x;
    const vec4 entry =
        mix(mix(area_light_table[first], area_light_table[first + 1], share.x),
            mix(area_light_table[first + 32], area_light_table[first + 33], share.x), share.y);
    const vec3 flat_view = view - surface.normal * dot(view, surface.normal);
    const vec3 up = abs(surface.normal.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0);
    const vec3 side = dot(flat_view, flat_view) > 1e-8 ? normalize(flat_view)
                                                       : normalize(cross(up, surface.normal));
    const mat3 local = transpose(mat3(side, cross(surface.normal, side), surface.normal));
    return mat3(entry.x, 0.0, entry.z, 0.0, 1.0, 0.0, entry.y, 0.0, entry.w) * local;
}

// Shares of what a surface reflects that come from the rectangle.
struct AreaShares {
    float diffuse;
    float specular;
};

AreaShares area_shares(Light light, Surface surface, vec3 surface_normal, vec3 position,
                       mat3 lobe) {
    const vec3 middle = light.position_range.xyz - position;
    const vec3 side = light.side.xyz;
    const vec3 up = cross(normalize(side), light.direction_type.xyz) * light.side.w;
    // Whether any corner is in front of the surface.
    if (dot(middle, surface_normal) + abs(dot(side, surface_normal)) +
            abs(dot(up, surface_normal)) <= 0.0) {
        return AreaShares(0.0, 0.0);
    }
    const vec3 helper = abs(surface.normal.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0);
    const vec3 tangent = normalize(cross(helper, surface.normal));
    const mat3 local =
        transpose(mat3(tangent, cross(surface.normal, tangent), surface.normal));
    return AreaShares(covered_share(local, middle, side, up),
                      covered_share(lobe, middle, side, up));
}

// Light that each square meter of an area light sends in each direction. Fades out at the range.
vec3 area_radiance(Light light, vec3 position) {
    const vec3 offset = light.position_range.xyz - position;
    const float ratio =
        dot(offset, offset) / (light.position_range.w * light.position_range.w);
    const float window = clamp(1.0 - ratio * ratio, 0.0, 1.0);
    return light.color.rgb * window * window / (4.0 * length(light.side.xyz) * light.side.w);
}
#endif

// From this roughness on, reflections of light probes get wider, up to the other one.
const float kSharpest = 0.3;
const float kWidest = 0.8;

struct Lit {
    vec3 diffuse;
    vec3 specular;
    vec3 reflectance;  // share of all light that is reflected without entering the surface
};

// Screen_light is what screen-space reflections found, multiplied by how much of the reflection that
// is. Surface_normal is without the bumps of a normal map, which do not cast or receive shadows.
// Declare first_error() before including this. It returns where simpler levels of the surface begin
// to show, see roughness.glsl.
Lit light_surface(Surface surface, vec3 surface_normal, vec3 position, float visibility,
                  vec4 screen_light, vec2 pixel) {
    const vec3 view = normalize(frame.camera_position.xyz - position);
#ifdef RICH
    const vec3 bounce_color = surface.diffuse_color;
    const Surface coat = Surface(surface.normal, vec3(0.0), vec3(0.04), surface.roughness);
    vec3 along = vec3(0.0);
    vec3 bent_normal = surface.normal;
    if (finish.kind == kClearCoat) {
        surface.roughness = finish.detail;
    } else if (finish.kind == kSkin && finish.strength > 0.0) {
        // Its color is added when the light has spread, or details of its texture would blur too.
        surface.diffuse_color = vec3(1.0);
    } else if (finish.kind == kBrushed) {
        along = decode_scratches(finish.detail, surface.normal);
        // Reflections of the surroundings are stretched by bending the normal toward the viewer
        // (Revie 2011).
        const vec3 toward = normalize(cross(cross(along, view) + surface.normal * 1e-4, along));
        bent_normal = normalize(mix(surface.normal, toward, 0.7 * finish.strength));
    }
#else
#define bounce_color surface.diffuse_color
#define bent_normal surface.normal
#endif
    const float n_dot_v = clamp(dot(surface.normal, view), 1e-4, 1.0);
    const vec3 specular_share = specular_albedo(surface, n_dot_v);
    const vec3 specular_scale =
        multiscatter_scale(surface.f0, specular_albedo_terms(surface.roughness, n_dot_v));

    const vec3 diffuse_share =
        (1.0 - specular_share) * eon_albedo(surface.diffuse_color, surface.roughness, n_dot_v);
    // Light probes know which part of the sky is visible, and what covers the rest.
    const vec3 mirrored = reflection_direction(bent_normal, view, surface.roughness);
    const ProbeLight nearby =
        probe_light(position, surface_normal, surface.normal, view, mirrored);
    // The reflections of light probes are too sharp for rough surfaces, which see as much of their
    // surroundings as light that enters them does. Between walls, all that is up would be sky.
    const float wide = nearby.confidence * smoothstep(kSharpest, kWidest, surface.roughness);
    const vec3 in_water = light_through_water(position);
    const vec3 reflected =
        mix(in_water * sky_light(sky_reflection, mirrored, surface.roughness * (frame.sky.z - 1.0)) *
                    mix(1.0, nearby.sky, nearby.confidence) +
                nearby.reflected * nearby.confidence,
            nearby.diffuse, wide);
    const vec3 ambient =
        mix(in_water * sky_light(sky_diffuse, surface.normal, 0.0), nearby.diffuse,
            nearby.confidence);
#ifdef RICH
    // How much light gets through the layer on top. What it reflects is missing below.
    float below = 1.0;
    vec3 fuzz = vec3(0.0);
    float fuzz_share = 0.0;
    float coat_share = 0.0;
    vec4 coat_screen = vec4(0.0);
    if (finish.kind == kClearCoat) {
        coat_share = specular_albedo(coat, n_dot_v).r * finish.strength;
        below = 1.0 - coat_share;
        coat_screen = screen_light;
        screen_light = vec4(0.0);
    } else if (finish.kind == kCloth) {
        const float brightest =
            max(max(bounce_color.r, bounce_color.g), max(bounce_color.b, 0.01));
        fuzz = mix(vec3(1.0), bounce_color / brightest, finish.tint) * finish.strength;
        fuzz_share = sheen_albedo(finish.detail, n_dot_v);
        below = 1.0 - fuzz_share * finish.strength;
    } else if (finish.kind == kBrushed) {
        // What is on the screen was not looked up along the scratches.
        screen_light *= 1.0 - finish.strength;
    }
#endif
    Lit lit;
    lit.reflectance = specular_share;
    lit.specular = specular_share *
                   (screen_light.rgb + reflected * (1.0 - screen_light.a) *
                                           specular_visibility(visibility, surface.roughness,
                                                               n_dot_v));
    const vec4 around = mirror_light(position, mirrored, surface.roughness);
    lit.specular = mix(lit.specular, specular_share * around.rgb, around.a);
    lit.diffuse = ambient * diffuse_share *
                  bounced_visibility(visibility, bounce_color);
#ifdef RICH
    if (below < 1.0) {
        lit.diffuse *= below;
        lit.specular *= below;
        const float seen = specular_visibility(visibility, coat.roughness, n_dot_v);
        if (finish.kind == kCloth) {
            lit.specular += fuzz * fuzz_share * ambient * visibility;
        } else {
            const vec3 mirror = reflection_direction(coat.normal, view, coat.roughness);
            const vec3 sharp = sky_light(sky_reflection, mirror,
                                         coat.roughness * (frame.sky.z - 1.0)) *
                                   mix(1.0, nearby.sky, nearby.confidence) +
                               nearby.reflected * nearby.confidence;
            const vec4 live = mirror_light(position, mirror, coat.roughness);
            lit.specular += coat_share * mix(coat_screen.rgb + sharp * (1.0 - coat_screen.a) * seen,
                                             live.rgb, live.a);
        }
    }
#endif

    const TileLookup lookup = find_lights(pixel, position);
    for (uint word = 0; word < lookup.words; ++word) {
        for (uint bits = lights_in_word(lookup, word); bits != 0; bits &= bits - 1) {
            const uint index = word * 32 + findLSB(bits);
            const Light light = lights[index];
            vec3 to_light;
            vec4 shadow;
            vec3 color = incoming_together(index, position, to_light, shadow);
            if (color == vec3(0.0)) continue;
#ifdef AREA_LIGHTS
            const bool area = uint(light.direction_type.w) == kArea;
            AreaShares shares = AreaShares(0.0, 0.0);
            if (area) {
                shares = area_shares(light, surface, surface_normal, position,
                                     reflection_lobe(surface, n_dot_v, view));
                if (shares.diffuse <= 0.0 && shares.specular <= 0.0) continue;
            }
#else
            const bool area = false;
#endif
            const bool behind = !area && (dot(surface.normal, to_light) <= 0.0 ||
                                          dot(surface_normal, to_light) <= 0.0);
#ifdef RICH
            const bool shines_through = !area && finish.kind == kLeaf;
#else
            const bool shines_through = false;
#endif
            if (behind && !shines_through) continue;
#ifdef KNOWN_VISIBILITY
            const float visible = KNOWN_VISIBILITY(light, shadow, position);
            if (visible == 0.0) continue;
#else
            float visible = 1.0;
            if (shadow.z > 0.0) {
                const bool directional = uint(light.direction_type.w) == kDirectional;
                const vec3 light_position = light.position_range.xyz;
                const ShadowReceiver receiver = ShadowReceiver(
                    position,
                    shines_through && dot(surface_normal, to_light) < 0.0 ? -surface_normal
                                                                          : surface_normal,
                    to_light, light_position,
                    directional ? 0.0 : distance(light_position, position), uint(shadow.y),
                    uint(shadow.z), first_error());
                visible = light_visibility(receiver, shadow.x, pixel);
            }
#endif
#ifdef RICH
            if (shines_through) {
                // On its way through, light takes on more of the color.
                const float brightest = max(max(bounce_color.r, bounce_color.g),
                                            max(bounce_color.b, 0.01));
                lit.diffuse += color * visible * finish.strength * bounce_color *
                               mix(vec3(1.0), bounce_color / brightest, 0.5) *
                               leaf_light(surface.normal, to_light, view);
                if (behind) continue;
            }
#endif
            float n_dot_l = clamp(dot(surface.normal, to_light), 1e-4, 1.0);
#ifdef AREA_LIGHTS
            // The middle of a large light can be behind a surface that still gets light from the rest,
            // at about this angle. Rough surfaces divide by it, and would be far too bright.
            if (area) n_dot_l = max(n_dot_l, sqrt(shares.diffuse));
#endif
            const vec3 diffuse = (1.0 - specular_share) *
                                 eon_diffuse(surface.diffuse_color, surface.roughness, n_dot_l,
                                             n_dot_v, dot(to_light, view));
#ifdef AREA_LIGHTS
            if (area) {
                vec3 radiance = area_radiance(light, position) * visible;
#ifdef RICH
                if (finish.kind == kClearCoat) {
                    lit.specular += radiance * coat_share *
                                    area_shares(light, coat, surface_normal, position,
                                                reflection_lobe(coat, n_dot_v, view)).specular;
                }
                lit.specular += radiance * shares.diffuse * fuzz * fuzz_share;
                radiance *= below;
#endif
                lit.diffuse += radiance * shares.diffuse * kPi * diffuse;
                lit.specular += radiance * shares.specular * specular_share;
                continue;
            }
#endif
            color *= n_dot_l * visible;
            const vec3 half_vector = normalize(to_light + view);
            const float n_dot_h = clamp(dot(surface.normal, half_vector), 0.0, 1.0);
            const float l_dot_h = clamp(dot(to_light, half_vector), 0.0, 1.0);
#ifdef RICH
            vec3 shine = ggx_specular(surface, n_dot_l, n_dot_v, n_dot_h, l_dot_h);
            if (finish.kind == kClearCoat) {
                lit.specular += color * finish.strength *
                                ggx_specular(coat, n_dot_l, n_dot_v, n_dot_h, l_dot_h);
            } else if (finish.kind == kCloth) {
                lit.specular += color * fuzz * sheen(finish.detail, n_dot_l, n_dot_v, n_dot_h);
            } else if (finish.kind == kBrushed) {
                const float alpha = max(surface.roughness * surface.roughness, 0.002);
                shine = (surface.f0 + (1.0 - surface.f0) * pow(1.0 - l_dot_h, 5.0)) *
                        stretched_ggx(alpha, 0.95 * finish.strength, along, surface.normal, to_light,
                                      view, half_vector, n_dot_l, n_dot_v, n_dot_h);
            }
            color *= below;
            lit.specular += color * specular_scale * shine;
#else
            lit.specular += color * specular_scale *
                            ggx_specular(surface, n_dot_l, n_dot_v, n_dot_h, l_dot_h);
#endif
            lit.diffuse += color * diffuse;
        }
    }
#ifdef RICH
    if (finish.kind == kLeaf) lit.specular *= finish.detail;
#endif
    return lit;
}
