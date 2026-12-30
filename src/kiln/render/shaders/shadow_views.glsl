// Must match ShadowView in shadows.h.
struct ShadowView {
    mat4 view_projection;
    vec4 scale;
    vec4 tile;  // corner and size of the map, as shares of a layer, and the layer
    vec4 eye;   // where levels of detail are looked at from, and what is added to each distance
};
layout(set = 0, binding = 5, std430) readonly buffer ShadowViews { ShadowView shadow_views[]; };
