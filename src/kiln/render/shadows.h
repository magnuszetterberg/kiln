#pragma once

#include <glm/glm.hpp>
#include <vector>

#include "kiln/render/render_scene.h"

namespace kiln {

struct Bounds {
    glm::vec3 low{0.0f};
    glm::vec3 high{0.0f};
};

// One shadow map to draw. Matches the ShadowView struct in shadows.glsl.
struct ShadowView {
    glm::mat4 view_projection;
    // x: width of a texel, in meters for directional lights, or per meter of distance for others.
    // y: depth range in meters for directional lights, or the near plane for others.
    // z: the far plane, for point and spot lights.
    glm::vec4 scale;
};

struct ShadowPlan {
    // Directional lights use one view per cascade, from near to far. Point lights use one per cube
    // face, in the order +X, -X, +Y, -Y, +Z, -Z.
    struct LightViews {
        int first = 0;
        int count = 0;  // 0 if the light casts no shadows
        // Directional lights: one more view for what the light probes see. Others: same as first.
        int probes = 0;
    };
    std::vector<ShadowView> views;
    std::vector<LightViews> lights;  // one per light in the scene
};

constexpr int kShadowCascades = 4;
constexpr int kMaxShadowViews = 32;

// Decides which shadow maps to draw. If there are too many, the lights closest to the camera win.
// Resolution is the width of each shadow map in pixels. Without probes, the light probes of the
// scene get no shadow maps.
ShadowPlan plan_shadows(const RenderScene& scene, float aspect, const Bounds& casters,
                        int resolution, bool probes = true);

}  // namespace kiln
