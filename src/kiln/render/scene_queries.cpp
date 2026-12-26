#include "kiln/render/scene_queries.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace kiln {
namespace {

struct Box {
    glm::vec3 low{std::numeric_limits<float>::max()};
    glm::vec3 high{std::numeric_limits<float>::lowest()};
};

// The meshes of a scene, with their sizes.
class Shapes {
public:
    explicit Shapes(const RenderScene& scene) : scene_(scene) {
        for (const std::string& name : builtin_meshes())
            builtin_.push_back(make_builtin_mesh(name));
    }

    const Geometry& geometry(uint32_t mesh) const {
        return mesh < builtin_.size() ? builtin_[mesh] : *scene_.meshes[mesh - builtin_.size()];
    }

    const Box& box(uint32_t mesh) {
        const auto [found, added] = boxes_.try_emplace(mesh);
        if (added) {
            for (const Vertex& vertex : geometry(mesh).vertices) {
                found->second.low = glm::min(found->second.low, vertex.position);
                found->second.high = glm::max(found->second.high, vertex.position);
            }
        }
        return found->second;
    }

private:
    const RenderScene& scene_;
    std::vector<Geometry> builtin_;
    std::map<uint32_t, Box> boxes_;
};

// How much of the picture's half height or width a meter covers at a distance of one meter.
glm::vec2 lens(const RenderScene& scene, glm::vec2 screen) {
    const float y = 1.0f / std::tan(glm::radians(scene.camera.fov) * 0.5f);
    return {y * screen.y / screen.x, y};
}

// Whether a line that starts at the origin of the box's space hits it before `limit`.
bool hits_box(const Box& box, glm::vec3 origin, glm::vec3 direction, float limit) {
    const glm::vec3 a = (box.low - origin) / direction;
    const glm::vec3 b = (box.high - origin) / direction;
    const glm::vec3 first = glm::min(a, b);
    const glm::vec3 last = glm::max(a, b);
    const float enter = std::max({first.x, first.y, first.z, 0.0f});
    const float leave = std::min({last.x, last.y, last.z, limit});
    return enter <= leave;
}

// Möller and Trumbore 1997, for triangles seen from either side.
std::optional<float> hit_triangle(glm::vec3 origin, glm::vec3 direction, glm::vec3 a, glm::vec3 b,
                                  glm::vec3 c) {
    const glm::vec3 ab = b - a;
    const glm::vec3 ac = c - a;
    const glm::vec3 p = glm::cross(direction, ac);
    const float size = glm::dot(ab, p);
    if (size == 0.0f) return std::nullopt;
    const glm::vec3 from = origin - a;
    const float u = glm::dot(from, p) / size;
    if (u < 0.0f || u > 1.0f) return std::nullopt;
    const glm::vec3 q = glm::cross(from, ab);
    const float v = glm::dot(direction, q) / size;
    if (v < 0.0f || u + v > 1.0f) return std::nullopt;
    const float distance = glm::dot(ac, q) / size;
    return distance > 0.0f ? std::optional(distance) : std::nullopt;
}

}  // namespace

std::vector<VisibleEntity> visible_entities(const RenderScene& scene, glm::vec2 screen) {
    Shapes shapes(scene);
    const glm::mat4 view = glm::inverse(scene.camera_world);
    const glm::vec2 scale = lens(scene, screen);
    std::map<Entity, VisibleEntity> found;
    for (const RenderScene::Instance& instance : scene.instances) {
        const Box& box = shapes.box(instance.mesh);
        const glm::mat4 to_view = view * instance.world;
        glm::vec3 corners[8];
        for (size_t i = 0; i < 8; ++i) {
            const glm::vec3 corner((i & 1) != 0 ? box.high.x : box.low.x,
                                   (i & 2) != 0 ? box.high.y : box.low.y,
                                   (i & 4) != 0 ? box.high.z : box.low.z);
            corners[i] = to_view * glm::vec4(corner, 1.0f);
        }
        glm::vec2 low(std::numeric_limits<float>::max());
        glm::vec2 high(std::numeric_limits<float>::lowest());
        const auto add = [&](glm::vec3 point) {
            const glm::vec2 place = glm::vec2(point) * scale / -point.z;
            const glm::vec2 pixel = glm::vec2(place.x + 1.0f, 1.0f - place.y) * 0.5f * screen;
            low = glm::min(low, pixel);
            high = glm::max(high, pixel);
        };
        // Where an edge of the box crosses the plane just in front of the camera, it is cut off.
        const float near = -scene.camera.near_plane;
        for (size_t i = 0; i < 8; ++i) {
            if (corners[i].z <= near) add(corners[i]);
            for (const size_t bit : {size_t{1}, size_t{2}, size_t{4}}) {
                const size_t k = i | bit;
                if (k == i || (corners[i].z <= near) == (corners[k].z <= near)) continue;
                const float share = (near - corners[i].z) / (corners[k].z - corners[i].z);
                add(glm::mix(corners[i], corners[k], share));
            }
        }
        low = glm::max(low, glm::vec2(0.0f));
        high = glm::min(high, screen);
        if (low.x >= high.x || low.y >= high.y) continue;
        const float distance =
            glm::length(glm::vec3(to_view * glm::vec4((box.low + box.high) * 0.5f, 1.0f)));
        if (distance > scene.camera.far_plane + glm::length(box.high - box.low)) continue;
        const auto [entry, added] =
            found.try_emplace(instance.entity, VisibleEntity{instance.entity, low, high, distance});
        entry->second.low = glm::min(entry->second.low, low);
        entry->second.high = glm::max(entry->second.high, high);
        entry->second.distance = std::min(entry->second.distance, distance);
    }
    std::vector<VisibleEntity> result;
    for (const auto& [entity, visible] : found) result.push_back(visible);
    std::sort(result.begin(), result.end(), [](const VisibleEntity& a, const VisibleEntity& b) {
        return a.distance != b.distance ? a.distance < b.distance : a.entity < b.entity;
    });
    return result;
}

std::optional<PickedEntity> pick_entity(const RenderScene& scene, glm::vec2 screen,
                                        glm::vec2 pixel) {
    Shapes shapes(scene);
    const glm::vec2 place(pixel.x / screen.x * 2.0f - 1.0f, 1.0f - pixel.y / screen.y * 2.0f);
    const glm::vec3 eye(scene.camera_world[3]);
    const glm::vec3 direction = glm::normalize(glm::mat3(scene.camera_world) *
                                               glm::vec3(place / lens(scene, screen), -1.0f));
    std::optional<PickedEntity> nearest;
    float limit = scene.camera.far_plane;
    for (const RenderScene::Instance& instance : scene.instances) {
        // In the space of the mesh, distances along the line stay the same if the direction keeps
        // its changed length.
        const glm::mat4 inverse = glm::inverse(instance.world);
        const glm::vec3 from(inverse * glm::vec4(eye, 1.0f));
        const glm::vec3 along = glm::mat3(inverse) * direction;
        if (!hits_box(shapes.box(instance.mesh), from, along, limit)) continue;
        const Geometry& geometry = shapes.geometry(instance.mesh);
        for (size_t i = 0; i + 2 < geometry.indices.size(); i += 3) {
            const auto corner = [&](size_t k) {
                return geometry.vertices[geometry.indices[i + k]].position;
            };
            const auto distance = hit_triangle(from, along, corner(0), corner(1), corner(2));
            if (!distance || *distance >= limit) continue;
            limit = *distance;
            nearest = PickedEntity{instance.entity, eye + direction * limit, limit};
        }
    }
    return nearest;
}

}  // namespace kiln
