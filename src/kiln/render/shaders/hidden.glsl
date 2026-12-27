// Finds what is hidden behind other things, in a pyramid of depth values.
#extension GL_EXT_samplerless_texture_functions : require
layout(set = 0, binding = 256, std140) uniform View {
    mat4 to_view;
    vec4 projection;  // scale of X and Y, and how far the picture is moved
    vec4 depth;       // see depth_to_distance in frame.glsl. z: the near plane
    vec4 size;        // of the picture in pixels, and the number of levels
} view;
layout(set = 0, binding = 0) uniform texture2D pyramid;

// The lowest and highest place of a sphere on one axis of the picture. See Mara and McGuire 2013,
// 2D Polyhedral Bounds of a Clipped, Perspective-Projected 3D Sphere.
vec2 extent(float side, float away, float radius) {
    const float tangent = sqrt(max(side * side + away * away - radius * radius, 0.0));
    return vec2((tangent * side - radius * away) / (tangent * away + radius * side),
                (tangent * side + radius * away) / (tangent * away - radius * side));
}

bool is_hidden(vec4 sphere) {
    const vec3 center = (view.to_view * vec4(sphere.xyz, 1.0)).xyz;
    const float away = -center.z;
    const float nearest = away - sphere.w;
    if (nearest <= view.depth.z) return false;
    const vec2 x = extent(center.x, away, sphere.w) * view.projection.x + view.projection.z;
    const vec2 y = -(extent(center.y, away, sphere.w) * view.projection.y + view.projection.w).yx;
    // One pixel more on each side, because of rounding.
    const vec2 low = (vec2(x.x, y.x) * 0.5 + 0.5) * view.size.xy - 1.0;
    const vec2 high = (vec2(x.y, y.y) * 0.5 + 0.5) * view.size.xy + 1.0;
    if (any(lessThan(high, vec2(0.0))) || any(greaterThanEqual(low, view.size.xy))) return false;
    const uvec2 first = uvec2(max(low, 0.0));
    const uvec2 last = uvec2(min(high, view.size.xy - 1.0));
    const uint largest = uint(view.size.z) - 1;
    uint level = 0;
    while (level < largest && any(greaterThan((last >> (level + 1)) - (first >> (level + 1)), uvec2(1)))) {
        ++level;
    }
    const ivec2 a = ivec2(first >> (level + 1));
    const ivec2 b = ivec2(last >> (level + 1));
    const int l = int(level);
    const float farthest = min(min(texelFetch(pyramid, a, l).r, texelFetch(pyramid, b, l).r),
                               min(texelFetch(pyramid, ivec2(a.x, b.y), l).r,
                                   texelFetch(pyramid, ivec2(b.x, a.y), l).r));
    return (1.0 / nearest - view.depth.y) / view.depth.x < farthest;
}
