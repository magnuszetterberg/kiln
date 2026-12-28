#include "kiln/scene/world.h"

#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace kiln {
namespace {

// Something that moves further than this in one tick was put elsewhere, and did not fly there.
constexpr float kJump = 6.0f;

glm::mat4 between(const Transform& from, const Transform& to, float share) {
    if (from == to || glm::distance(from.position, to.position) > kJump) return to.matrix();
    const glm::quat turn = glm::slerp(glm::quat(glm::radians(from.rotation)),
                                      glm::quat(glm::radians(to.rotation)), share);
    const glm::mat4 moved =
        glm::translate(glm::mat4(1.0f), glm::mix(from.position, to.position, share));
    return glm::scale(moved * glm::mat4_cast(turn), glm::mix(from.scale, to.scale, share));
}

}  // namespace

World::World(ComponentTypes types)
    : types_(types != nullptr ? std::move(types) : builtin_component_types()) {
    for (const ComponentType& type : *types_) storages_.emplace(type.id, type.make_storage());
}

const ComponentType* World::find_component_type(const std::string& name) const {
    for (const ComponentType& type : *types_) {
        if (type.layout.name == name) return &type;
    }
    return nullptr;
}

std::vector<std::string> World::component_names() const {
    std::vector<std::string> names;
    for (const ComponentType& type : *types_) names.push_back(type.layout.name);
    return names;
}

std::vector<Entity> World::with(const ComponentType& type) const {
    return handles(storages_.at(type.id)->owners());
}

std::vector<Entity> World::handles(const std::vector<uint32_t>& indices) const {
    std::vector<Entity> found;
    found.reserve(indices.size());
    for (const uint32_t index : indices) found.push_back({index, slots_[index].generation});
    return found;
}

Result<Entity> World::create(const std::string& name) {
    if (name.empty()) return Error{"an entity needs a name", "choose a unique name"};
    if (by_name_.contains(name)) {
        return Error{"an entity named \"" + name + "\" already exists", "choose a unique name"};
    }
    uint32_t index = static_cast<uint32_t>(slots_.size());
    if (free_.empty()) {
        slots_.emplace_back();
    } else {
        index = free_.back();
        free_.pop_back();
    }
    Slot& slot = slots_[index];
    slot.alive = true;
    slot.order = next_order_++;
    slot.name = name;
    slot.parent = {};
    slot.prefab = nullptr;
    slot.part_of_prefab = false;
    slot.pose = nullptr;
    slot.shapes = nullptr;
    slot.kept.reset();
    const Entity entity{index, slot.generation};
    by_name_.emplace(name, entity);
    return entity;
}

void World::destroy(Entity entity) {
    if (!alive(entity)) return;
    for (uint32_t i = 0; i < slots_.size(); ++i) {
        const Slot& other = slots_[i];
        if (other.alive && other.parent == entity) destroy({i, other.generation});
    }
    for (auto& [type, components] : storages_) components->remove(entity.index);
    Slot& slot = slots_[entity.index];
    by_name_.erase(slot.name);
    slot.alive = false;
    ++slot.generation;
    free_.push_back(entity.index);
}

bool World::alive(Entity entity) const {
    return entity.index < slots_.size() && slots_[entity.index].alive &&
           slots_[entity.index].generation == entity.generation;
}

Entity World::find(const std::string& name) const {
    const auto found = by_name_.find(name);
    return found != by_name_.end() ? found->second : Entity{};
}

const std::string& World::name(Entity entity) const {
    static const std::string none;
    return alive(entity) ? slots_[entity.index].name : none;
}

std::vector<std::string> World::names() const {
    std::vector<std::string> all;
    for (const Entity entity : entities()) all.push_back(name(entity));
    return all;
}

std::vector<Entity> World::entities() const {
    std::vector<Entity> all;
    for (uint32_t index = 0; index < slots_.size(); ++index) {
        if (slots_[index].alive) all.push_back({index, slots_[index].generation});
    }
    std::sort(all.begin(), all.end(),
              [this](Entity a, Entity b) { return slots_[a.index].order < slots_[b.index].order; });
    return all;
}

bool World::set_parent(Entity child, Entity new_parent) {
    if (!alive(child)) return false;
    for (Entity above = new_parent; alive(above); above = parent(above)) {
        if (above == child) return false;
    }
    slots_[child.index].parent = new_parent;
    return true;
}

Entity World::parent(Entity entity) const {
    return alive(entity) ? slots_[entity.index].parent : Entity{};
}

glm::mat4 World::world_matrix(Entity entity) const {
    glm::mat4 matrix(1.0f);
    for (; alive(entity); entity = parent(entity)) {
        if (const Transform* transform = get<Transform>(entity)) {
            const std::optional<Transform>& before = slots_[entity.index].kept;
            matrix = (blend_ < 1.0f && before ? between(*before, *transform, blend_)
                                              : transform->matrix()) *
                     matrix;
        }
    }
    return matrix;
}

void World::keep_transforms() {
    for (Slot& slot : slots_) slot.kept.reset();
    for (const Entity entity : with<Transform>()) {
        slots_[entity.index].kept = *get<Transform>(entity);
    }
}

void* World::add(const ComponentType& type, Entity entity) {
    return alive(entity) ? storages_.at(type.id)->add(entity.index) : nullptr;
}

void* World::get(const ComponentType& type, Entity entity) const {
    return alive(entity) ? storages_.at(type.id)->get(entity.index) : nullptr;
}

void World::remove(const ComponentType& type, Entity entity) {
    if (alive(entity)) storages_.at(type.id)->remove(entity.index);
}

void World::set_pose(Entity entity, Pose pose) {
    if (alive(entity)) slots_[entity.index].pose = std::move(pose);
}

World::Pose World::pose(Entity entity) const {
    return alive(entity) ? slots_[entity.index].pose : nullptr;
}

const float* World::AnimatedShapes::find(const std::string& name) const {
    const auto found = std::lower_bound(names->begin(), names->end(), name);
    if (found == names->end() || *found != name) return nullptr;
    return &weights[static_cast<size_t>(found - names->begin())];
}

void World::set_shapes(Entity entity, ShapeWeights shapes) {
    if (alive(entity)) slots_[entity.index].shapes = std::move(shapes);
}

World::ShapeWeights World::shapes(Entity entity) const {
    return alive(entity) ? slots_[entity.index].shapes : nullptr;
}

void World::set_prefab(Entity entity, PrefabUse use) {
    if (alive(entity)) slots_[entity.index].prefab = std::make_shared<PrefabUse>(std::move(use));
}

const World::PrefabUse* World::prefab(Entity entity) const {
    return alive(entity) ? slots_[entity.index].prefab.get() : nullptr;
}

void World::set_part_of_prefab(Entity entity) {
    if (alive(entity)) slots_[entity.index].part_of_prefab = true;
}

bool World::part_of_prefab(Entity entity) const {
    return alive(entity) && slots_[entity.index].part_of_prefab;
}

bool has_body(const World& world, Entity entity) {
    const Collider* collider = world.get<Collider>(entity);
    return (collider != nullptr && !collider->part) || world.get<RigidBody>(entity) != nullptr;
}

Entity body_of(const World& world, Entity entity) {
    while (world.alive(entity) && !has_body(world, entity)) entity = world.parent(entity);
    return entity;
}

Entity joint_partner(const World& world, Entity entity, const Joint& joint) {
    if (joint.to.empty()) return body_of(world, world.parent(entity));
    const std::string& name = world.name(entity);
    const size_t slash = name.rfind('/');
    if (slash != std::string::npos) {
        const Entity near = world.find(name.substr(0, slash + 1) + joint.to);
        if (world.alive(near)) return near;
    }
    return world.find(joint.to);
}

Entity main_camera(const World& world) {
    const std::vector<Entity> cameras = world.with<Camera>();
    for (const Entity camera : cameras) {
        if (world.get<RosCamera>(camera) == nullptr) return camera;
    }
    return cameras.empty() ? Entity{} : cameras.front();
}

}  // namespace kiln
