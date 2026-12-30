#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "light_grid.glsl"
#include "shadow_surface.glsl"
#include "shadow_tiles.glsl"

// Finds out which lamps light all of a tile, and which light nothing of it. See shadow_tiles.glsl.
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 384, rgba32ui) writeonly uniform uimage2D result;

const int kTileSamples = 32;  // of 4 texels each
const uint kAllDark = 0xAAAAAAAAu;

// Whether a lamp reaches no corner of the tile either. Its light can end between two pixels.
bool is_out_of_reach(uint index, ivec2 corner) {
    for (int i = 0; i < 4; ++i) {
        const ivec2 place = min(corner + ivec2(i & 1, i >> 1) * (kShadowTile - 1),
                                ivec2(frame.target_size) - 1);
        const float depth = surface_depth(place);
        vec3 to_light;
        vec4 shadow;
        if (depth > 0.0 && incoming_together(index, world_position(vec2(place) + 0.5, depth),
                                             to_light, shadow) != vec3(0.0)) {
            return false;
        }
    }
    return true;
}

void main() {
    const ivec2 tile = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(tile, imageSize(result)))) return;
    const ivec2 last = ivec2(frame.target_size) - 1;
    const ivec2 corner = tile * kShadowTile;
    const ivec2 middle = min(corner + kShadowTile / 2, last);
    const vec2 pixel = vec2(middle) + 0.5;
    const float depth = surface_depth(middle);
    const vec3 position = world_position(pixel, depth);
    const vec3 facing_up = surface_normal(middle, vec3(0.0, 1.0, 0.0));
    // All pixels must be on the plane of the one in the middle, and face the same way. A blade of grass
    // can face away from a lamp that lights all around it. Waves are never quite flat.
#ifdef WATER
    const float kFlat = 0.03;  // in meters
#else
    const float kFlat = 0.0;
#endif
    float around = 0.0;
    float off = 0.0;
    float alike = 1.0;
    bool any_surface = false;
    for (int i = 0; i < kShadowTile * kShadowTile; ++i) {
        const ivec2 place = min(corner + ivec2(i % kShadowTile, i / kShadowTile), last);
        const float other = surface_depth(place);
        if (other == 0.0) continue;  // the sky, or not this surface
        any_surface = true;
        if (depth == 0.0) break;
        const vec3 offset = world_position(vec2(place) + 0.5, other) - position;
        around = max(around, length(offset));
        off = max(off, abs(dot(offset, facing_up)));
        alike = min(alike, dot(surface_normal(place, vec3(0.0, 1.0, 0.0)), facing_up));
    }
    if (!any_surface || is_out_of_sight(pixel.x / frame.target_size.x)) {
        imageStore(result, tile, uvec4(kAllDark));
        return;
    }
    if (depth == 0.0 || off > max(0.1 * around, kFlat) || alike < 0.9) {
        imageStore(result, tile, uvec4(~0u));
        return;
    }
    // Lamps that are not in the sets do not reach this place.
    uvec4 states = uvec4(kAllDark);
    const vec3 eye = frame.camera_position.xyz;
    const float first_error = surface_first_error(middle);
    // Another pattern in every frame, and one that neighbors do not have.
    const float noise = gradient_noise(vec2(tile));
    const TileLookup lookup = find_lights(pixel, position);
    for (uint word = 0; word < lookup.words; ++word) {
        for (uint bits = lights_in_word(lookup, word); bits != 0; bits &= bits - 1) {
            const uint index = word * 32 + findLSB(bits);
            const float number = lights[index].cone.w;
            if (number == 0.0 || number > float(kTileLights)) continue;
            vec3 to_light;
            vec4 shadow;
            const bool is_lit =
                incoming_together(index, position, to_light, shadow) != vec3(0.0);
            const vec3 normal = surface_normal(middle, to_light);
            const float facing = dot(normal, to_light);
            const bool is_area = uint(lights[index].direction_type.w) == kArea;
            const uint bit = uint(number) * 2 - 2;
            if (is_lit ? !is_area && facing < -0.05 : is_out_of_reach(index, corner)) continue;
            if (!is_lit || facing <= 0.0) {
                states[bit / 32] |= kUnknown << (bit % 32);
                continue;
            }
            const vec3 light_position = lights[index].position_range.xyz;
            const bool directional = uint(lights[index].direction_type.w) == kDirectional;
            const ShadowReceiver receiver = ShadowReceiver(
                position, normal, to_light, light_position,
                directional ? 0.0 : distance(light_position, position), uint(shadow.y),
                uint(shadow.z), first_error);
            ShadowSearch s;
            uint state = kUnsure;
            if (start_search(receiver, shadow.x, around, noise, s)) {
                vec3 found = vec3(0.0);
                for (int i = 0; i < kTileSamples; ++i) {
                    // Each stands for the search of one pixel of the tile, which is as dense toward
                    // the middle as in light_visibility. Thin shadows need that.
                    const int number = i % (kShadowTile * kShadowTile);
                    const ivec2 other = corner + ivec2(number % kShadowTile, number / kShadowTile);
#ifdef WATER
                    const float there = surface_depth(min(other, last));
                    vec3 start = there > 0.0 ? world_position(vec2(other) + 0.5, there) - position
                                             : vec3(0.0);
#else
                    const vec3 toward = toward_pixel(vec2(other) + 0.5);
                    const float along = dot(toward, normal);
                    const float away =
                        abs(along) > 1e-6 ? dot(position - eye, normal) / along : 0.0;
                    vec3 start = away > 0.0 ? eye + toward * away - position : vec3(0.0);
#endif
                    start *= min(1.0, around / max(length(start), 1e-9));
                    const float share = fract((float(i) + 0.5) * 0.61803399 + noise);
                    const float angle = (float(i) * 0.75487767 + noise * 7.0) * 2.0 * kPi;
                    const vec2 own = pow(share, 1.5) * vec2(cos(angle), sin(angle)) *
                                     (s.radius - around);
                    found += find_blockers(receiver, s, shadow.x, around, own, start * s.basis);
                    // Neither all nor nothing.
                    if (found.x > 0.0 && found.z < float(i * 4 + 4)) break;
                }
                if (found.x == 0.0) state = kLit;
                if (found.z == float(kTileSamples * 4) && s.fade == 0.0) state = kDark;
            }
            states[bit / 32] ^= (kDark ^ state) << (bit % 32);
        }
    }
    imageStore(result, tile, states);
}
