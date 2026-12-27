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
    float enter = 0.0f;
    float leave = limit;
    for (int axis = 0; axis < 3; ++axis) {
        // Dividing by 0 has no answer for a line that runs along a side of the box.
        if (direction[axis] == 0.0f) {
            if (origin[axis] < box.low[axis] || origin[axis] > box.high[axis]) return false;
            continue;
        }
        const float a = (box.low[axis] - origin[axis]) / direction[axis];
        const float b = (box.high[axis] - origin[axis]) / direction[axis];
        enter = std::max(enter, std::min(a, b));
        leave = std::min(leave, std::max(a, b));
    }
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

// Calls found with the place, mesh, and entity of everything that is not a landscape.
template <typename Found>
void for_each_mesh(const RenderScene& scene, Found found) {
    for (const RenderScene::Instance& instance : scene.instances) {
        found(instance.world, instance.mesh, instance.entity);
    }
    const glm::vec3 eye(scene.camera_world[3]);
    for (const RenderScene::CopiedMesh& copies : scene.copies) {
        // Nobody asks for a blade of grass.
        if (copies.places->cover() != nullptr) continue;
        copies.places->for_each([&](const Copy& copy) {
            const glm::mat4 world = copies.world * copy.matrix();
            if (copies.in_range(world[3], eye)) found(world, copies.mesh, copies.entity);
        });
    }
}

// Calls found with each of the smallest patches.
template <typename Found>
void for_each_patch(const Terrain& terrain, Found found) {
    for (uint32_t z = 0; z < terrain.across(0); ++z) {
        for (uint32_t x = 0; x < terrain.across(0); ++x) found(Terrain::Place{0, x, z});
    }
}

}  // namespace

std::vector<VisibleEntity> visible_entities(const RenderScene& scene, glm::vec2 screen) {
    Shapes shapes(scene);
    const glm::mat4 view = glm::inverse(scene.camera_world);
    const glm::vec2 scale = lens(scene, screen);
    std::map<Entity, VisibleEntity> found;
    const auto look_at = [&](const glm::mat4& world, const Box& box, Entity entity) {
        const glm::mat4 to_view = view * world;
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
        if (low.x >= high.x || low.y >= high.y) return;
        const float distance =
            glm::length(glm::vec3(to_view * glm::vec4((box.low + box.high) * 0.5f, 1.0f)));
        if (distance > scene.camera.far_plane + glm::length(box.high - box.low)) return;
        const auto [entry, added] =
            found.try_emplace(entity, VisibleEntity{entity, low, high, distance});
        entry->second.low = glm::min(entry->second.low, low);
        entry->second.high = glm::max(entry->second.high, high);
        entry->second.distance = std::min(entry->second.distance, distance);
    };
    for_each_mesh(scene, [&](const glm::mat4& world, uint32_t mesh, Entity entity) {
        look_at(world, shapes.box(mesh), entity);
    });
    for (const RenderScene::Ground& ground : scene.grounds) {
        for_each_patch(*ground.terrain, [&](const Terrain::Place& place) {
            const Terrain::Box box = ground.terrain->box(place);
            look_at(ground.world, {box.low, box.high}, ground.entity);
        });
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
    // Where the line is in the space of something. Distances along it stay the same if the
    // direction keeps its changed length.
    const auto line_in = [&](const glm::mat4& world) {
        const glm::mat4 inverse = glm::inverse(world);
        return std::pair(glm::vec3(inverse * glm::vec4(eye, 1.0f)), glm::mat3(inverse) * direction);
    };
    const auto keep = [&](std::optional<float> distance, Entity entity) {
        if (!distance || *distance >= limit) return;
        limit = *distance;
        nearest = PickedEntity{entity, eye + direction * limit, limit};
    };
    for_each_mesh(scene, [&](const glm::mat4& world, uint32_t mesh, Entity entity) {
        const auto [from, along] = line_in(world);
        if (!hits_box(shapes.box(mesh), from, along, limit)) return;
        const Geometry& geometry = shapes.geometry(mesh);
        for (size_t i = 0; i + 2 < geometry.indices.size(); i += 3) {
            const auto corner = [&](size_t k) {
                return geometry.vertices[geometry.indices[i + k]].position;
            };
            keep(hit_triangle(from, along, corner(0), corner(1), corner(2)), entity);
        }
    });
    for (const RenderScene::Ground& ground : scene.grounds) {
        const auto line = line_in(ground.world);
        const Terrain& terrain = *ground.terrain;
        for_each_patch(terrain, [&](const Terrain::Place& patch) {
            const auto& [from, along] = line;
            const Terrain::Box box = terrain.box(patch);
            if (!hits_box({box.low, box.high}, from, along, limit)) return;
            const uint32_t last = terrain.points - 1;
            constexpr uint32_t kSquares = Terrain::kPatchSquares;
            for (uint32_t z = patch.z * kSquares; z < std::min((patch.z + 1) * kSquares, last);
                 ++z) {
                for (uint32_t x = patch.x * kSquares; x < std::min((patch.x + 1) * kSquares, last);
                     ++x) {
                    const glm::vec3 a = terrain.position(x, z);
                    const glm::vec3 b = terrain.position(x + 1, z + 1);
                    keep(hit_triangle(from, along, a, terrain.position(x, z + 1), b),
                         ground.entity);
                    keep(hit_triangle(from, along, a, b, terrain.position(x + 1, z)),
                         ground.entity);
                }
            }
        });
    }
    return nearest;
}

}  // namespace kiln
