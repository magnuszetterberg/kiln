#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#define AREA_LIGHTS
#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "shadow_tiles.glsl"
layout(set = 0, binding = 23) uniform utexture2D shadow_tiles;
layout(set = 0, binding = 24) uniform utexture2DArray shadow_edges;
#include "known_shadows.glsl"
#include "light_surface.glsl"
#include "fog.glsl"
#include "refraction.glsl"
#include "water.glsl"
#include "water_color.glsl"

layout(location = 0) in vec2 in_place;
layout(location = 1) flat in uint in_water;
layout(location = 2) in vec4 in_clip;
layout(location = 3) in vec4 in_past_clip;
layout(location = 4) in float in_height;
layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_velocity;

const float kIndex = 1.333;

float hash(vec2 cell) {
    const vec3 p = fract(vec3(cell.xyx) * 0.1031);
    const vec3 q = p + dot(p, p.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

float lumps(vec2 place) {
    const vec2 cell = floor(place);
    const vec2 at = smoothstep(0.0, 1.0, fract(place));
    return mix(mix(hash(cell), hash(cell + vec2(1, 0)), at.x),
               mix(hash(cell + vec2(0, 1)), hash(cell + vec2(1, 1)), at.x), at.y);
}

// What the surface reflects of the picture. Alpha is how sure that is.
vec4 reflected_on_screen(vec3 position, vec3 direction, float roughness, float noise) {
    const int kSteps = 14;
    const vec4 first = frame.view_projection * vec4(position, 1.0);
    const vec4 change = frame.view_projection * vec4(direction, 0.0);
    const float start = first.w;
    // Each step is this much longer than the one before. The noise hides them.
    const float growth = 1.35 + 0.4 * noise;
    float along = 0.03 * start;
    float before = 0.0;
    vec2 hit_uv = vec2(0.0);
    float wide = 0.0;
    int i = 0;
    while (true) {
        // All pixels take their steps first, and then look for the exact place. The GPU works on many
        // at once, and would do the second part again for each step at which one of them needs it.
        bool is_behind = false;
        for (; i < kSteps; ++i) {
            const vec4 clip = first + change * along;
            const vec2 uv = clip.xy / clip.w * vec2(0.5, -0.5) + 0.5;
            if (clip.w <= 0.0 || any(greaterThan(abs(uv - 0.5), vec2(0.5)))) break;
            const float there = distance_behind(uv);
            is_behind = clip.w > there && there > 0.98 * start;
            if (is_behind) break;
            before = along;
            along *= growth;
        }
        if (!is_behind) return vec4(0.0);
        // Halving finds the place where the way goes in.
        float near = before;
        float far = along;
        for (int step = 0; step < 5; ++step) {
            const float middle = 0.5 * (near + far);
            const vec4 seen = first + change * middle;
            const vec2 seen_uv = seen.xy / seen.w * vec2(0.5, -0.5) + 0.5;
            if (seen.w > distance_behind(seen_uv)) {
                far = middle;
            } else {
                near = middle;
            }
        }
        const vec4 hit = first + change * far;
        hit_uv = hit.xy / hit.w * vec2(0.5, -0.5) + 0.5;
        wide = roughness * roughness * far * frame.camera_up_pixel_scale.w / hit.w;
        // Not if it only went past behind something.
        if (hit.w - distance_behind(hit_uv) < 0.03 * hit.w + 0.05) break;
        before = along;
        along *= growth;
        ++i;
    }
    const vec2 edge = min(hit_uv, 1.0 - hit_uv);
    const float sure = smoothstep(0.0, 0.08, min(edge.x, edge.y)) *
                       (1.0 - smoothstep(0.35, 0.6, roughness));
    return vec4(textureLod(sampler2D(behind, sky_sampler), hit_uv, log2(max(wide, 1.0))).rgb, 1.0) *
           sure;
}

// Nothing is known about what is outside of the picture. Toward its edge, light bends less and less,
// by at most this share of the way there. With more, many rows of water would show the same few rows
// of the ground, which look like streaks.
vec2 stay_inside(vec2 from, vec2 to) {
    const float kShare = 0.3;
    const vec2 change = to - from;
    const vec2 most =
        kShare * max(mix(from, 1.0 - from, greaterThan(change, vec2(0.0))), vec2(1e-4));
    // Nearly unchanged up to half of the most, and then never more than it.
    const vec2 part = min(abs(change) / most, vec2(100.0));
    return from + sign(change) * most * part / pow(1.0 + part * part * part * part, vec2(0.25));
}

// The start of the way is hidden by something in front of the water. Returns how far along the way it
// ends, or 1 if it does not end before.
float find_open(vec2 from, vec2 way, float distance_here) {
    const int kSteps = 8;
    float hidden = 0.0;
    float open = 1.0;
    for (int i = 1; i < kSteps; ++i) {
        const float along = float(i) / float(kSteps);
        if (any(greaterThan(abs(from + way * along - 0.5), vec2(0.5)))) return 1.0;
        if (distance_behind(from + way * along) > distance_here) {
            open = along;
            break;
        }
        hidden = along;
    }
    for (int i = 0; i < 4; ++i) {
        const float middle = 0.5 * (hidden + open);
        if (distance_behind(from + way * middle) > distance_here) {
            open = middle;
        } else {
            hidden = middle;
        }
    }
    // One pixel more, or the picture would be mixed with what is in front.
    return min(open + 1.0 / max(length(way * frame.target_size), 1.0), 1.0);
}

// What would be seen in a place where something stands in front of the water: a mix of what is around
// it, nearly all from where it ends first. Without_bend is the way to where light that does not bend
// comes from. Found is where the colors come from.
vec3 seen_around(vec2 place, vec2 without_bend, float distance_here, out vec3 found) {
    const vec2 pixels = without_bend * frame.target_size;
    const vec2 aside = vec2(-pixels.y, pixels.x) / frame.target_size;
    const vec2 ways[4] = {without_bend, -without_bend, aside, -aside};
    vec3 sum = vec3(0.0);
    float weights = 0.0;
    found = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        const float edge = find_open(place, ways[i], distance_here);
        // Bright ground far away would still show in dark water with a lower power. Never quite 0
        // where it is known that there is something to see.
        const float weight = pow(max(edge, 1e-3), -3.0) - (i == 0 ? 0.99 : 1.0);
        if (weight <= 0.0) continue;
        // As far behind the edge as the place is in front of it. If all looked at the edge itself,
        // its colors would be stretched into streaks.
        vec2 uv = place + ways[i] * min(2.0 * edge, 1.0);
        if (any(greaterThan(abs(uv - 0.5), vec2(0.5))) || distance_behind(uv) <= distance_here) {
            uv = place + ways[i] * edge;
        }
        sum += weight * textureLod(sampler2D(behind, sky_sampler), uv, 0.0).rgb;
        found += weight * (frame.camera_position.xyz +
                           toward_pixel(uv * frame.target_size) * distance_behind(uv));
        weights += weight;
    }
    found /= weights;
    return sum / weights;
}

void main() {
    const vec2 dx = dFdx(in_place);
    const vec2 dy = dFdy(in_place);
    const float wide = max(length(dx), length(dy));
    const float narrow = max(min(length(dx), length(dy)), wide / 8.0);

    vec2 slope = vec2(0.0);
    vec2 stretch = vec2(0.0);
    float lost = 0.0;
    // Gusts of wind make ripples stronger in some places. This also hides that they repeat.
    const float gusts = mix(0.45, 1.45, 0.6 * lumps(in_place * 0.09) + 0.4 * lumps(in_place * 0.31));
    const float lifted =
        smoothstep(-0.3, 1.5, in_height / max(waters[in_water].half_size.z, 1e-3));
    float broken = 0.0;
    for (uint size = 0; size < kWaveSizes; ++size) {
        const float layer = float(in_water * kWaveSizes + size);
        const vec2 uv = on_wave_tile(waters[in_water], size, in_place);
        const vec2 uv_dx = on_wave_tile(waters[in_water], size, dx);
        const vec2 uv_dy = on_wave_tile(waters[in_water], size, dy);
        const vec4 found = textureGrad(sampler2DArray(wave_slopes, wave_sampler), vec3(uv, layer),
                                       uv_dx, uv_dy);
        const float strength = size == 0 ? 1.0 : gusts;
        slope += found.xy * strength;
        stretch += found.zw * strength;
        // Waves that are too small to see make the surface look rough.
        const float level =
            clamp(log2(max(narrow * float(textureSize(wave_slopes, 0).x) / waters[in_water].tiles[size], 1.0)),
                  0.0, float(kVarianceLevels - 1));
        lost += strength * strength *
                mix(waters[in_water].variance[uint(level)][size],
                    waters[in_water].variance[min(uint(level) + 1, kVarianceLevels - 1)][size], fract(level));
        if (size < 2) {
            const float part =
                textureGrad(sampler2DArray(wave_foam, wave_sampler),
                            vec3(uv, layer), uv_dx, uv_dy).r;
            // Smaller waves break where larger ones lift them.
            broken = max(broken, part * (size == 0 ? 1.0 : lifted));
        }
    }
    // The tops of waves break where all sizes together push the surface together. Behind them, foam
    // stays for a while.
    const float limit = waters[in_water].breaking.x;
    const float push = -(stretch.x + stretch.y) * waters[in_water].breaking.y;
    broken = max(0.75 * broken, lifted * smoothstep(limit - 0.3, limit + 0.7, push));
    slope /= max(1.0 + waters[in_water].half_size.w * wave_freedom(waters[in_water], in_place) * stretch, vec2(0.3));
    vec3 normal = mat3(waters[in_water].place) * normalize(vec3(-slope.x, 1.0, -slope.y));

    const vec3 position = world_position(gl_FragCoord.xy, gl_FragCoord.z);
    const vec3 view = normalize(frame.camera_position.xyz - position);
    const bool from_below = !gl_FrontFacing;
    if (from_below) normal = -normal;
    // Slopes that face away are hidden behind others.
    const float facing = dot(normal, view);
    if (facing < 0.03) normal = normalize(normal + view * (0.03 - facing));
    const float roughness = clamp(sqrt(sqrt(lost)), 0.04, 0.7);
    const float noise = gradient_noise(gl_FragCoord.xy);
    vec3 mirrored = reflect(-view, normal);
    if (!from_below && mirrored.y < 0.02) {
        // Reflected onto another wave, which reflects it up.
        mirrored = normalize(vec3(mirrored.x, max(-mirrored.y, 0.02), mirrored.z));
        normal = normalize(view + mirrored);
    }

    // What is below. Light bends where it enters.
    const vec2 pixel_uv = gl_FragCoord.xy / frame.target_size;
    const float distance_here = on_screen(position).z;
    const vec3 seen_from = frame.camera_position.xyz;
    const float straight_distance = distance_behind(pixel_uv);
    const vec3 straight = seen_from - view * length(seen_from - position) * straight_distance /
                                          max(distance_here, 1e-4);
    const float straight_way = distance(straight, position);
    vec3 through = refract(-view, normal, from_below ? kIndex : 1.0 / kIndex);
    const bool trapped = dot(through, through) < 0.5;
    vec3 seen = vec3(0.0);
    vec3 found = straight;
    bool is_bent = false;
    if (!trapped) {
        // Down to the same depth. It is a shorter way, because bent light goes down more steeply.
        const float down = from_below ? straight_way
                                      : max(position.y - straight.y, 0.0) / max(-through.y, 0.1);
        const float reach = min(min(down, straight_way),
                                from_below ? 50.0 : waters[in_water].color_clarity.w * 2.0);
        const vec3 place = on_screen(position + through * reach);
        const vec2 bent = stay_inside(pixel_uv, place.xy);
        is_bent = place.z > 0.0;
        if (is_bent) {
            const float there = distance_behind(bent);
            if (there > distance_here) {
                seen = textureLod(sampler2D(behind, sky_sampler), bent, 0.0).rgb;
                found = seen_from + toward_pixel(bent * frame.target_size) * there;
            } else {
                // Something stands in front of the water there. With light that does not bend, the
                // water would show its shape once more, because that comes from somewhere else.
                seen = seen_around(bent, pixel_uv - bent, distance_here, found);
            }
        }
    }
    if (!is_bent) seen = textureLod(sampler2D(behind, sky_sampler), pixel_uv, 0.0).rgb;

    Surface surface = make_surface(vec3(1.0), 0.0, roughness, normal);
    surface.f0 = vec3(0.02);
    // Seen from straight above, water reflects next to nothing.
    vec4 on_picture = vec4(0.0);
    if (dot(normal, view) < 0.75) {
        on_picture = reflected_on_screen(position, mirrored, roughness, noise);
    }
    // From below, there is only the sky and the mirror.
    Lit lit;
    if (!from_below) {
        lit = light_surface(surface, vec3(0.0, 1.0, 0.0), position, 1.0, on_picture,
                            gl_FragCoord.xy);
    }

    const vec3 color = waters[in_water].color_clarity.rgb;
    vec3 result;
    if (from_below) {
        // The sky fits into a circle above. Outside of it, the surface is a mirror.
        const float cosine = trapped ? 0.0 : abs(dot(through, normal));
        const float share = trapped ? 1.0 : 0.02 + 0.98 * pow(1.0 - cosine, 5.0);
        const vec3 inside = color * (waters[in_water].light.rgb + sky_light(sky_diffuse, vec3(0, 1, 0), 0.0));
        result = mix(seen, on_picture.a > 0.5 ? on_picture.rgb / on_picture.a : inside, share);
    } else {
        // As if light did not bend. It would take a shorter way, but this is the color that water
        // has in games, and it does not jump where only the straight view finds the ground.
        const float way = max(position.y - found.y, 0.0) / max(view.y, 0.02);
        const vec3 left = exp(-way * water_extinction(waters[in_water]));
        const float deep = max(position.y - found.y, 0.0);
        const vec3 lit_floor = seen * mix(vec3(1.0), caustics(waters[in_water], in_water, found, deep), 0.7);
        // Light also shines through the tops of waves toward the camera, most where their back faces
        // the sun. It has lost less on the way than light from below.
        vec3 inside = lit.diffuse;
        const float crest = clamp(in_height / (2.5 * waters[in_water].half_size.z + 0.02), 0.0, 1.0);
        const vec3 sun = waters[in_water].sun.xyz;
        const float toward_sun = clamp(dot(-view, sun) * 0.6 + 0.4, 0.0, 1.0);
        const float back = clamp(0.35 - 1.5 * dot(normal.xz, sun.xz), 0.0, 1.0);
        inside += waters[in_water].light.rgb * 3.0 * crest * crest * back * toward_sun * toward_sun;
        // Nothing is reflected where the water ends at the shore.
        const float edge = smoothstep(0.0, 0.03, straight_way);
        result = mix(seen, lit_floor * left * (1.0 - lit.reflectance) +
                               color * inside * (1.0 - left) + lit.specular, edge);

        const float shallow = position.y - straight.y;
        const float shore = clamp(1.0 - shallow / (0.12 + 2.5 * waters[in_water].half_size.z), 0.0, 1.0) *
                            clamp(5.0 * waters[in_water].half_size.z, 0.0, 1.0);
        const float patches = 0.65 + 0.7 * lumps(in_place * 0.7);
        const float wanted = clamp(max(broken * patches, shore * shore * 0.7) * waters[in_water].past_place.w, 0.0, 1.0);
        float covered = 0.0;
        if (wanted > 0.0) {
            // Holes that are too small to see far away give way to larger ones.
            const float scale = log2(max(wide / 0.03, 1.0)) * 0.5;
            const float near_size = 6.0 * exp2(2.0 * floor(scale));
            const float lace =
                mix(textureGrad(sampler2D(foam_lace, wave_sampler), in_place / near_size, dx / near_size, dy / near_size).r,
                    textureGrad(sampler2D(foam_lace, wave_sampler), in_place / (4.0 * near_size),
                                dx / (4.0 * near_size), dy / (4.0 * near_size)).r, fract(scale));
            // Very far away, only the average is visible.
            covered = mix(smoothstep(1.0 - wanted, 1.3 - wanted, lace), wanted * 0.7,
                          smoothstep(0.5, 4.0, wide));
            // Small bubbles under the surface make water bright around the foam.
            const float under = wanted * wanted * (1.0 - covered);
            const vec3 hue = color / max(max(color.r, color.g), max(color.b, 1e-3));
            result = mix(result, lit.diffuse * (0.16 + 0.29 * hue), under * edge * 0.5);
        }
        result = mix(result, 0.85 * lit.diffuse, covered * edge * 0.95);
    }
    const vec4 fog = fog_toward(position);
    // What is seen through the water already has its fog.
    out_color = vec4(from_below ? result : result * fog.a + fog.rgb, 1.0);
    const vec2 now = pixel_uv - frame.jitter.xy / frame.target_size;
    out_velocity = now - (in_past_clip.xy / in_past_clip.w * vec2(0.5, -0.5) + 0.5);
}
