// The surface that shadow tiles are found for. Include after frame.glsl.
#include "roughness.glsl"
layout(set = 0, binding = 0) uniform texture2D depth_buffer;
#ifdef WATER
layout(set = 0, binding = 1) uniform texture2D solid_depth;
#else
layout(set = 0, binding = 1) uniform texture2D normal_roughness;
layout(set = 0, binding = 2) uniform texture2D surface_normals;
#include "finish.glsl"
// A single pixel if nothing in the scene has a finish.
layout(set = 0, binding = 8) uniform texture2D finishes;

// Lamps behind a leaf light it too.
bool shines_through(ivec2 place) {
    return textureSize(finishes, 0).x > 1 &&
           decode_finish(texelFetch(finishes, place, 0)).kind == kLeaf;
}
#endif

// 0 where the surface is not seen.
float surface_depth(ivec2 place) {
    const float depth = texelFetch(depth_buffer, place, 0).r;
#ifdef WATER
    if (depth <= texelFetch(solid_depth, place, 0).r) return 0.0;
#endif
    return depth;
}

vec3 surface_normal(ivec2 place, vec3 to_light) {
#ifdef WATER
    // Without its waves. Lamps can also be below, for a camera that is there too.
    return vec3(0.0, to_light.y < 0.0 ? -1.0 : 1.0, 0.0);
#else
    const vec3 normal = decode_direction(texelFetch(surface_normals, place, 0).rg);
    return dot(normal, to_light) < 0.0 && shines_through(place) ? -normal : normal;
#endif
}

// From which on the maps can show a simpler level of the surface, in meters.
float surface_first_error(ivec2 place) {
#ifdef WATER
    return 1e10;
#else
    return stored_first_error(texelFetch(normal_roughness, place, 0).w);
#endif
}
