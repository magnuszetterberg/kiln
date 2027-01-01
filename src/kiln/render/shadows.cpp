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
    // In large steps, so that one thing that moves does not change the maps of everything else.
    const float step = std::exp2(std::ceil(std::log2(nearest - farthest + 0.01f)) - 5.0f);
    return {(std::floor(-nearest / step) - 0.1f) * step,
            (std::ceil(-farthest / step) + 0.1f) * step};
}

// The casters that can matter for what is in a box. Without a limit, depth would be too coarse in a
// world with more than one planet: with a base on the moon, a roof on Earth had the same depth as
// the floor below it, and the sun shone into the house.
Bounds casters_near(const Bounds& casters, const Bounds& box) {
    // The sun is so wide that small things have no shadow this far away. Mountains do.
    constexpr float kMountains = 10'000.0f;
    const glm::vec3 far(std::max(256.0f * glm::length(box.high - box.low), kMountains));
    const Bounds near{glm::max(casters.low, box.low - far), glm::min(casters.high, box.high + far)};
    return glm::all(glm::lessThanEqual(near.low, near.high)) ? near : box;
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
    // On another planet, positions are so coarse that a small box can lose its whole width.
    const glm::vec2 coarse = glm::max(glm::abs(low), glm::abs(high)) * 1e-6f;
    low -= coarse;
    high += coarse;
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
        // camera looks. The map is a little wider and moves in large steps, so that it does not
        // have to be drawn again all the time. They are whole texels, so shadow edges do not crawl.
        const float middle =
            std::min(slice_far, 0.5f * (slice_near + slice_far) * (1.0f + corner2));
        const float exact = std::sqrt((slice_far - middle) * (slice_far - middle) +
                                      slice_far * slice_far * corner2);
        const float radius = std::ceil(exact * 16.0f) / 16.0f;
        constexpr float kSteps = 8.0f;  // that a map is wide
        const float reach = radius / (1.0f - 1.0f / kSteps);
        const float texel = 2.0f * reach / resolution;
        const float step = 2.0f * reach / kSteps;
        const glm::vec3 place = eye + forward * middle;
        const glm::vec3 center(rotation * glm::vec4(place, 1.0f));
        const auto [near_plane, far_plane] =
            depth_range(rotation, casters_near(casters, {place - reach, place + reach}));
        const float x = std::round(center.x / step) * step;
        const float y = std::round(center.y / step) * step;
        // Near and far are swapped: depth is 1 at the light, as in the main camera.
        const glm::mat4 projection =
            glm::orthoRH_ZO(x - reach, x + reach, y - reach, y + reach, far_plane, near_plane);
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

// How wide a map must be for its texels to be about as large as the pixels of the picture.
uint32_t size_for(const RenderScene& scene, const RenderScene::LightSource& source, float detail,
                  uint32_t resolution) {
    const glm::vec3 offset = source.position - glm::vec3(scene.camera_world[3]);
    const float range = source.light.range;
    const uint32_t smallest = std::max(resolution >> (kShadowSizes - 1), 1u);
    // Behind the camera, only light probes and reflections notice it.
    if (glm::dot(offset, -glm::vec3(scene.camera_world[2])) < -range) return smallest;
    // Typical surfaces are half as far away from the light as it reaches.
    const float distance = std::max(glm::length(offset) - 0.5f * range, 0.25f * range);
    const bool narrow = views_needed(source.light) == 1;
    const float width = narrow ? std::tan(glm::radians(source.light.outer_angle)) : 1.0f;
    const float wanted = width * range * detail / distance;
    uint32_t size = resolution;
    while (size > smallest && static_cast<float>(size / 2) >= wanted) size /= 2;
    return size;
}

// Makes maps smaller until there is room for all. Those of the sun only if nothing else helps.
void make_fit(ShadowPlan& plan, uint32_t resolution) {
    const uint64_t layer = uint64_t{resolution} * resolution;
    const uint32_t smallest = std::max(resolution >> (kShadowSizes - 1), 1u);
    while (true) {
        uint64_t total = 0;
        for (const uint32_t size : plan.sizes) total += uint64_t{size} * size;
        if (total <= kMaxShadowLayers * layer) return;
        const auto is_sun = [&](size_t i) { return plan.views[i].scale.z == 0.0f; };
        bool only_suns = true;
        for (size_t i = 0; i < plan.views.size(); ++i) {
            only_suns = only_suns && (is_sun(i) || plan.sizes[i] <= smallest);
        }
        for (size_t i = 0; i < plan.views.size(); ++i) {
            if (is_sun(i) != only_suns || plan.sizes[i] <= smallest) continue;
            plan.sizes[i] /= 2;
            plan.views[i].scale.x *= 2.0f;
        }
    }
}

// Whether a lamp is on another planet. Rounding moves things by about as much as it reaches there,
// so no map could be right, and lamps next to each other would even share theirs. A lamp that is
// far from the camera but not from the origin still has good ones, which light probes use.
bool is_out_of_this_world(const RenderScene::LightSource& source, glm::vec3 eye) {
    const float away = std::min(glm::length(source.position), glm::distance(source.position, eye));
    return away * 1e-6f > source.light.range;
}

}  // namespace

ProbeMaps share_probe_maps(const std::vector<RenderScene::ProbeVolume>& volumes) {
    const auto width = [](const Bounds& box) {
        const glm::vec3 size = box.high - box.low;
        return std::max({size.x, size.y, size.z});
    };
    ProbeMaps maps;
    for (const RenderScene::ProbeVolume& volume : volumes) {
        // Probes see a little further than the space between them.
        const glm::vec3 reach = volume.size * 0.75f + volume.spacing * 2.0f;
        const Bounds own{volume.center - reach, volume.center + reach};
        uint32_t map = 0;
        for (; map < maps.boxes.size(); ++map) {
            Bounds& box = maps.boxes[map];
            const Bounds both{glm::min(box.low, own.low), glm::max(box.high, own.high)};
            if (width(both) > 2.0f * std::max(width(box), width(own))) continue;
            box = both;
            break;
        }
        if (map == maps.boxes.size()) maps.boxes.push_back(own);
        maps.of_volume.push_back(map);
    }
    return maps;
}

std::vector<uint32_t> share_directions(const std::vector<RenderScene::LightSource>& lights) {
    // The middle of one is inside of what the other covers in the sky. Lights that are placed by
    // hand are never exactly where the sun or the moon is, but this hides in the soft edges of
    // shadows.
    const auto same = [&](uint32_t a, uint32_t b) {
        const float angle = std::max(lights[a].light.angle, lights[b].light.angle);
        const float most = glm::radians(std::clamp(0.5f * angle, 0.01f, 0.25f));
        return glm::distance(lights[a].direction, lights[b].direction) < most;
    };
    const auto brightness = [&](uint32_t i) {
        return glm::dot(lights[i].light.color, glm::vec3(1.0f)) * lights[i].light.intensity;
    };
    std::vector<uint32_t> order;
    for (uint32_t i = 0; i < lights.size(); ++i) {
        const Light& light = lights[i].light;
        if (light.type == LightType::kDirectional && light.shadows && brightness(i) > 0.0f) {
            order.push_back(i);
        }
    }
    std::stable_sort(order.begin(), order.end(),
                     [&](uint32_t a, uint32_t b) { return brightness(a) > brightness(b); });
    std::vector<uint32_t> result(lights.size());
    std::iota(result.begin(), result.end(), 0u);
    for (size_t i = 1; i < order.size(); ++i) {
        for (size_t k = 0; k < i; ++k) {
            if (result[order[k]] != order[k]) continue;
            if (!same(order[i], order[k])) continue;
            result[order[i]] = order[k];
            break;
        }
    }
    return result;
}

ShadowPlan plan_shadows(const RenderScene& scene, float aspect, const Bounds& casters,
                        int resolution, float detail, bool probes) {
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

    const ProbeMaps maps =
        share_probe_maps(probes ? scene.probes : std::vector<RenderScene::ProbeVolume>());
    const std::vector<uint32_t> shared = share_directions(scene.lights);
    for (const size_t index : order) {
        if (shared[index] != index) continue;
        const RenderScene::LightSource& source = scene.lights[index];
        const Light& light = source.light;
        const int count = views_needed(light);
        const int for_probes =
            light.type == LightType::kDirectional ? static_cast<int>(maps.boxes.size()) : 0;
        const int total = count + for_probes;
        const int first = static_cast<int>(plan.views.size());
        if (!light.shadows || light.intensity <= 0.0f || first + total > kMaxShadowViews) continue;
        if (light.type == LightType::kDirectional) {
            add_cascades(scene, source, aspect, casters, texels, plan.views);
            for (const Bounds& box : maps.boxes) {
                add_box(source, box, casters_near(casters, box), texels, plan.views);
            }
        } else {
            if (is_out_of_this_world(source, eye)) continue;
            const uint32_t size =
                size_for(scene, source, detail, static_cast<uint32_t>(resolution));
            const float size_in_texels = static_cast<float>(size);
            const glm::vec3 closest = glm::clamp(source.position, casters.low, casters.high);
            if (glm::distance(closest, source.position) > light.range) continue;
            if (count == 1) {
                // A little wider than the cone, so that soft edges have something to sample.
                const float half_width = std::tan(glm::radians(light.outer_angle)) + 0.05f;
                add_perspective(source, source.direction, half_width, size_in_texels, plan.views);
            } else {
                for (const glm::vec3 axis :
                     {glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, 0, 1)}) {
                    add_perspective(source, axis, 1.0f, size_in_texels, plan.views);
                    add_perspective(source, -axis, 1.0f, size_in_texels, plan.views);
                }
            }
            plan.sizes.resize(plan.views.size(), size);
        }
        plan.sizes.resize(plan.views.size(), static_cast<uint32_t>(resolution));
        plan.lights[index] = {first, count, for_probes > 0 ? first + count : first, for_probes};
    }
    for (size_t i = 0; i < shared.size(); ++i) plan.lights[i] = plan.lights[shared[i]];
    make_fit(plan, static_cast<uint32_t>(resolution));
    return plan;
}

}  // namespace kiln
