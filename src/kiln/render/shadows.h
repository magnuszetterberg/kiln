#pragma once

#include <glm/glm.hpp>
#include <vector>

#include "kiln/render/render_scene.h"

namespace kiln {

struct Bounds {
    glm::vec3 low{0.0f};
    glm::vec3 high{0.0f};

    bool operator==(const Bounds&) const = default;
};

// One shadow map to draw. Matches the ShadowView struct in shadows.glsl.
struct ShadowView {
    glm::mat4 view_projection;
    // x: width of a texel, in meters for directional lights, or per meter of distance for others.
    // y: depth range in meters for directional lights, or the near plane for others.
    // z: the far plane, for point and spot lights.
    // w: how large the errors of meshes may be for each meter from the eye.
    glm::vec4 scale;
    // Where the map is: x and y of its corner, and its size, as shares of a layer. w: the layer.
    glm::vec4 tile{0.0f, 0.0f, 1.0f, 0.0f};
    glm::vec4 eye{0.0f};  // see CullView. w: eye_error
};

// For each light, the one whose shadows it uses: itself, or the brightest one that shines from the
// same direction. A sky often has a sun or a moon that a scene adds a light of its own to.
std::vector<uint32_t> share_directions(const std::vector<RenderScene::LightSource>& lights);

struct ShadowPlan {
    // Directional lights use one view per cascade, from near to far. Point lights use one per cube
    // face, in the order +X, -X, +Y, -Y, +Z, -Z.
    struct LightViews {
        int first = 0;
        int count = 0;  // 0 if the light casts no shadows
        // Directional lights: more views for what the light probes see, right after the others.
        // Others: same as first.
        int probes = 0;
        int probe_count = 0;
    };
    std::vector<ShadowView> views;
    std::vector<uint32_t> sizes;     // width of each map in pixels
    std::vector<LightViews> lights;  // one per light in the scene. Some have the same views
};

constexpr int kShadowCascades = 4;
constexpr int kMaxShadowViews = 1024;
// Maps are as wide as the resolution, or one half, a quarter, an eighth, or a sixteenth of it.
constexpr uint32_t kShadowSizes = 5;
// All maps together take at most as much memory as this many of the largest ones.
constexpr uint32_t kMaxShadowLayers = 16;

// What light probes see of directional lights. Volumes that are close to each other share a map.
// One map around rooms that are far apart would not show anything of either of them.
struct ProbeMaps {
    std::vector<Bounds> boxes;        // what each map covers
    std::vector<uint32_t> of_volume;  // which map each volume uses
};
ProbeMaps share_probe_maps(const std::vector<RenderScene::ProbeVolume>& volumes);

// Decides which shadow maps to draw. If there are too many, the lights closest to the camera win.
// Resolution is the width of the largest shadow maps in pixels. Lights that are far away or do not
// reach far get smaller ones. Detail is how many pixels a meter covers in the picture, at a
// distance of one meter. Probes are the boxes that are in use, which get maps of their own.
ShadowPlan plan_shadows(const RenderScene& scene, float aspect, const Bounds& casters,
                        int resolution, float detail,
                        const std::vector<RenderScene::ProbeVolume>& probes);

}  // namespace kiln
