// Must match ShadowView in shadows.h.
struct ShadowView {
    mat4 view_projection;
    vec4 scale;
    vec4 tile;  // corner and size of the map, as shares of a layer, and the layer
};
layout(set = 0, binding = 5, std430) readonly buffer ShadowViews { ShadowView shadow_views[]; };
