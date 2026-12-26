#include "kiln/render/shadows.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <numeric>

namespace kiln {
namespace {

glm::vec3 any_up(glm::vec3 forward) {
    return std::abs(forward.y) < 0.99f ? glm::vec3(0, 1, 0) : glm::vec3(0, 0, 1);
}

struct DepthRange {
    float near_plane;
    float far_plane;
};

glm::vec3 corner_of(const Bounds& box, int corner) {
    return {(corner & 1) != 0 ? box.high.x : box.low.x, (corner & 2) != 0 ? box.high.y : box.low.y,
            (corner & 4) != 0 ? box.high.z : box.low.z};
}

// Covers every caster, also those between a directional light and the visible area.
DepthRange depth_range(const glm::mat4& rotation, const Bounds& casters) {
    float nearest = -INFINITY;
    float farthest = INFINITY;
    for (int corner = 0; corner < 8; ++corner) {
        const float z = (rotation * glm::vec4(corner_of(casters, corner), 1.0f)).z;
        nearest = std::max(nearest, z);
        farthest = std::min(farthest, z);
    }
    const float margin = 0.01f + 0.001f * (nearest - farthest);
    return {-nearest - margin, -farthest + margin};
}

// One view of a directional light that covers a box.
void add_box(const RenderScene::LightSource& source, const Bounds& box, const Bounds& casters,
             float resolution, std::vector<ShadowView>& views) {
    const glm::mat4 rotation =
        glm::lookAtRH(glm::vec3(0.0f), source.direction, any_up(source.direction));
    const auto [near_plane, far_plane] = depth_range(rotation, casters);
    glm::vec2 low(INFINITY);
    glm::vec2 high(-INFINITY);
    for (int corner = 0; corner < 8; ++corner) {
        const glm::vec2 point(rotation * glm::vec4(corner_of(box, corner), 1.0f));
        low = glm::min(low, point);
        high = glm::max(high, point);
    }
    const glm::vec2 size = high - low;
    const glm::mat4 projection =
        glm::orthoRH_ZO(low.x, high.x, low.y, high.y, far_plane, near_plane);
    views.push_back({projection * rotation, glm::vec4(std::max(size.x, size.y) / resolution,
                                                      far_plane - near_plane, 0.0f, 0.0f)});
}

void add_cascades(const RenderScene& scene, const RenderScene::LightSource& source, float aspect,
                  const Bounds& casters, float resolution, std::vector<ShadowView>& views) {
    const glm::mat4 rotation =
        glm::lookAtRH(glm::vec3(0.0f), source.direction, any_up(source.direction));

    const auto [near_plane, far_plane] = depth_range(rotation, casters);

    const Camera& camera = scene.camera;
    const float start = camera.near_plane;
    const float end =
        std::max(std::min(source.light.shadow_distance, camera.far_plane), start * 1.01f);
    const float half_height = std::tan(glm::radians(camera.fov) * 0.5f);
    const float corner2 = half_height * half_height * (1.0f + aspect * aspect);
    const glm::vec3 eye(scene.camera_world[3]);
    const glm::vec3 forward = -glm::normalize(glm::vec3(scene.camera_world[2]));

    float slice_near = start;
    for (int i = 1; i <= kShadowCascades; ++i) {
        // Mostly logarithmic, so that texels look about equally large everywhere on screen.
        const float t = static_cast<float>(i) / static_cast<float>(kShadowCascades);
        const float slice_far =
            glm::mix(start + (end - start) * t, start * std::pow(end / start, t), 0.8f);

        // The smallest sphere around this slice of the view. Its size does not depend on where the
        // camera looks, and it moves by whole texels, so shadow edges do not crawl.
        const float middle =
            std::min(slice_far, 0.5f * (slice_near + slice_far) * (1.0f + corner2));
        const float exact = std::sqrt((slice_far - middle) * (slice_far - middle) +
                                      slice_far * slice_far * corner2);
        const float radius = std::ceil(exact * 16.0f) / 16.0f;
        const float texel = 2.0f * radius / resolution;
        const glm::vec3 center(rotation * glm::vec4(eye + forward * middle, 1.0f));
        const float x = std::floor(center.x / texel) * texel;
        const float y = std::floor(center.y / texel) * texel;
        // Near and far are swapped: depth is 1 at the light, as in the main camera.
        const glm::mat4 projection =
            glm::orthoRH_ZO(x - radius, x + radius, y - radius, y + radius, far_plane, near_plane);
        views.push_back(
            {projection * rotation, glm::vec4(texel, far_plane - near_plane, 0.0f, 0.0f)});
        slice_near = slice_far;
    }
}

void add_perspective(const RenderScene::LightSource& source, glm::vec3 forward, float half_width,
                     float resolution, std::vector<ShadowView>& views) {
    const float far_plane = source.light.range;
    const float near_plane = std::min(0.02f, far_plane * 0.5f);
    const glm::mat4 projection =
        glm::perspectiveRH_ZO(2.0f * std::atan(half_width), 1.0f, far_plane, near_plane);
    const glm::mat4 view =
        glm::lookAtRH(source.position, source.position + forward, any_up(forward));
    views.push_back({projection * view,
                     glm::vec4(2.0f * half_width / resolution, near_plane, far_plane, 0.0f)});
}

int views_needed(const Light& light) {
    if (light.type == LightType::kDirectional) return kShadowCascades;
    // One flat map cannot cover a very wide cone well.
    const bool narrow = light.type == LightType::kSpot && light.outer_angle <= 60.0f;
    return narrow ? 1 : 6;
}

}  // namespace

ShadowPlan plan_shadows(const RenderScene& scene, float aspect, const Bounds& casters,
                        int resolution, bool probes) {
    const float texels = static_cast<float>(resolution);
    ShadowPlan plan;
    plan.lights.resize(scene.lights.size());

    const glm::vec3 eye(scene.camera_world[3]);
    std::vector<float> distance;
    for (const RenderScene::LightSource& source : scene.lights) {
        const bool directional = source.light.type == LightType::kDirectional;
        distance.push_back(directional ? -INFINITY
                                       : glm::distance(source.position, eye) - source.light.range);
    }
    std::vector<size_t> order(scene.lights.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b) { return distance[a] < distance[b]; });

    for (const size_t index : order) {
        const RenderScene::LightSource& source = scene.lights[index];
        const Light& light = source.light;
        const int count = views_needed(light);
        const bool for_probes =
            probes && light.type == LightType::kDirectional && !scene.probes.empty();
        const int total = count + (for_probes ? 1 : 0);
        const int first = static_cast<int>(plan.views.size());
        if (!light.shadows || light.intensity <= 0.0f || first + total > kMaxShadowViews) continue;
        if (light.type == LightType::kDirectional) {
            add_cascades(scene, source, aspect, casters, texels, plan.views);
            if (for_probes) {
                // Probes see a little further than the space between them.
                Bounds around{glm::vec3(INFINITY), glm::vec3(-INFINITY)};
                for (const RenderScene::ProbeVolume& volume : scene.probes) {
                    const glm::vec3 reach = volume.size * 0.75f + volume.spacing * 2.0f;
                    around.low = glm::min(around.low, volume.center - reach);
                    around.high = glm::max(around.high, volume.center + reach);
                }
                add_box(source, around, casters, texels, plan.views);
            }
        } else {
            const glm::vec3 closest = glm::clamp(source.position, casters.low, casters.high);
            if (glm::distance(closest, source.position) > light.range) continue;
            if (count == 1) {
                // A little wider than the cone, so that soft edges have something to sample.
                const float half_width = std::tan(glm::radians(light.outer_angle)) + 0.05f;
                add_perspective(source, source.direction, half_width, texels, plan.views);
            } else {
                for (const glm::vec3 axis :
                     {glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, 0, 1)}) {
                    add_perspective(source, axis, 1.0f, texels, plan.views);
                    add_perspective(source, -axis, 1.0f, texels, plan.views);
                }
            }
        }
        plan.lights[index] = {first, count, for_probes ? first + count : first};
    }
    return plan;
}

}  // namespace kiln
