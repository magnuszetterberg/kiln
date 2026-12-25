#pragma once

#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "kiln/scene/world.h"

namespace kiln {

struct RayHit {
    Entity entity;
    glm::vec3 point{0.0f};
    float distance = 0.0f;
};

// Simulates every entity that has a collider. The world is the source of truth: bodies follow
// changes to components, and the results are written back to transforms.
class Physics {
public:
    explicit Physics(World& world);
    ~Physics();

    Physics(const Physics&) = delete;
    Physics& operator=(const Physics&) = delete;

    // Returns the pairs of entities that started touching.
    std::vector<std::pair<Entity, Entity>> step(float dt);

    // The nearest collider along a ray. The direction does not need to be normalized.
    std::optional<RayHit> raycast(glm::vec3 origin, glm::vec3 direction, float max_distance);

    // These do nothing for entities without a moving body.
    glm::vec3 velocity(Entity entity);
    void set_velocity(Entity entity, glm::vec3 velocity);
    void push(Entity entity, glm::vec3 impulse);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiln
