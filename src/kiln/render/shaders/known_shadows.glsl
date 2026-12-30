// What the passes for shadow tiles found out. Include after shadow_tiles.glsl, and after declaring
// shadow_tiles and shadow_edges.
#include "quick_shadow.glsl"
// How much of a lamp's light arrives, which is known by now. Shadow is as in Light.
float known_visibility(Light light, vec4 shadow, vec3 position) {
    if (shadow.z <= 0.0) return 1.0;
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const uint state = tile_state(texelFetch(shadow_tiles, pixel / kShadowTile, 0), light.cone.w);
    if (state != kUnsure) return state == kLit ? 1.0 : 0.0;
    const int layers = textureSize(shadow_edges, 0).z;
    for (int layer = 0; layer < layers; ++layer) {
        float visible;
        const uvec2 four = texelFetch(shadow_edges, ivec3(pixel, layer), 0).rg;
        if (find_visibility(four, light.cone.w, visible)) return visible;
    }
    // There was no room for all lamps.
    return quick_visibility(light, shadow, position);
}
#define KNOWN_VISIBILITY known_visibility
