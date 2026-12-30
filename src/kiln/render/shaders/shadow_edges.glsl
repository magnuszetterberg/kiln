#include "frame.glsl"
#include "directions.glsl"
#include "light.glsl"
#include "light_grid.glsl"
#include "shadow_surface.glsl"
#include "shadow_tiles.glsl"

// Looks closely at the shadows of lamps whose tile is unsure. This has a pass of its own because the
// shader for lighting would need so much more memory for each pixel that the GPU could work on far
// fewer of them at once, also where nothing is unsure.
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 6) uniform utexture2D shadow_tiles;
layout(set = 0, binding = 7, std430) readonly buffer Groups { uvec3 groups; uint tile_count; };
layout(set = 0, binding = 9, std430) readonly buffer Unsure { uint unsure_tiles[]; };
layout(set = 0, binding = 384, rg32ui) writeonly uniform uimage2DArray result;

void main() {
    const uint group = gl_WorkGroupID.y * kGroupsInRow + gl_WorkGroupID.x;
    const uvec2 in_group = gl_LocalInvocationID.xy / kShadowTile;
    const uint number = group * kTilesInGroup + in_group.y * 2 + in_group.x;
    if (number >= tile_count) return;
    const uint tile = unsure_tiles[number];
    const ivec2 place = ivec2(tile & 0xFFFF, tile >> 16) * kShadowTile +
                        ivec2(gl_LocalInvocationID.xy % kShadowTile);
    if (any(greaterThanEqual(place, ivec2(frame.target_size)))) return;
    const float depth = surface_depth(place);
    if (depth == 0.0) return;
    const vec2 pixel = vec2(place) + 0.5;
    if (is_out_of_sight(pixel.x / frame.target_size.x)) return;
    const uvec4 states = texelFetch(shadow_tiles, place / kShadowTile, 0);
    const vec3 position = world_position(pixel, depth);
    const int room = imageSize(result).z * 4;
    uvec2 four = uvec2(0);
    int count = 0;
    bool any_unsure = false;
    const TileLookup lookup = find_lights(pixel, position);
    for (uint word = 0; word < lookup.words; ++word) {
        for (uint bits = lights_in_word(lookup, word); bits != 0; bits &= bits - 1) {
            const uint index = word * 32 + findLSB(bits);
            const float number = lights[index].cone.w;
            if (number == 0.0 || tile_state(states, number) != kUnsure) continue;
            any_unsure = true;
            vec3 to_light;
            vec4 shadow;
            if (incoming_together(index, position, to_light, shadow) == vec3(0.0)) continue;
            const vec3 normal = surface_normal(place, to_light);
            const uint type = uint(lights[index].direction_type.w);
            if (type != kArea && dot(normal, to_light) <= 0.0) continue;
#ifndef WATER
            const vec3 bumpy = texelFetch(normal_roughness, place, 0).xyz;
            if (type != kArea && dot(normalize(bumpy), to_light) <= 0.0 && !shines_through(place)) {
                continue;
            }
#endif
            const vec3 light_position = lights[index].position_range.xyz;
            const ShadowReceiver receiver = ShadowReceiver(
                position, normal, to_light, light_position,
                type == kDirectional ? 0.0 : distance(light_position, position), uint(shadow.y),
                uint(shadow.z), surface_first_error(place));
            const uint packed = pack_visibility(number, light_visibility(receiver, shadow.x, pixel),
                                                gradient_noise(pixel.yx));
            four[count % 4 / 2] |= packed << (count % 2 * 16);
            if (++count % 4 == 0) {
                imageStore(result, ivec3(place, count / 4 - 1), uvec4(four, 0, 0));
                four = uvec2(0);
                if (count == room) return;
            }
        }
    }
    // Also where nothing was found, or lighting would read what an older frame left there.
    if (!any_unsure) return;
    for (int layer = count / 4; layer < room / 4; ++layer) {
        imageStore(result, ivec3(place, layer), uvec4(four, 0, 0));
        four = uvec2(0);
    }
}
