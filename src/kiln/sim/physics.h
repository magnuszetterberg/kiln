#pragma once

#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kiln/audio/acoustics.h"
#include "kiln/scene/world.h"
#include "kiln/sim/waters.h"

namespace kiln {

class Bodies;

struct RayHit {
    Entity entity;
    glm::vec3 point{0.0f};
    glm::vec3 normal{0.0f};
    float distance = 0.0f;
};

// Two colliders that started touching.
struct Contact {
    Entity a;
    Entity b;
    glm::vec3 point{0.0f};
    float speed = 0.0f;  // at which they hit each other, in meters per second
};

struct VehicleState {
    struct WheelState {
        Entity entity;
        Entity ground;      // not alive while the wheel is in the air
        float slip = 0.0f;  // speed of the tire over the ground in meters per second
    };
    float speed = 0.0f;  // forward, in meters per second
    float rpm = 0.0f;
    int gear = 0;  // -1 is reverse
    std::vector<WheelState> wheels;
};

struct JointState {
    // Degrees of a hinge, or meters of a slide. 0 for other joints.
    float position = 0.0f;
    float speed = 0.0f;
};

// Simulates every entity that has a collider. The world is the source of truth: bodies follow
// changes to components, and the results are written back to transforms.
class Physics : public Walls {
public:
    // Mesh files of colliders are relative to the root.
    Physics(World& world, std::filesystem::path root);
    ~Physics() override;

    // Makes bodies for a scene that was just loaded, so that scripts can cast rays and use vehicles
    // in its first tick.
    void prepare();

    Physics(const Physics&) = delete;
    Physics& operator=(const Physics&) = delete;

    // Returns what started touching.
    std::vector<Contact> step(float dt);
    // Problems that did not stop the simulation, since the last call.
    std::vector<std::string> take_messages();

    // The nearest collider along a ray. The direction does not need to be normalized.
    std::optional<RayHit> raycast(glm::vec3 origin, glm::vec3 direction, float max_distance,
                                  Entity ignored = {});
    // For sounds. Sensors do not stop them.
    std::optional<Hit> hit(glm::vec3 from, glm::vec3 direction, float distance,
                           const std::vector<Entity>& ignored) override;
    int count(glm::vec3 from, glm::vec3 to, const std::vector<Entity>& ignored) override;
    // Entities whose collider touches a sphere, in the order they were created.
    std::vector<Entity> overlap(glm::vec3 center, float radius);

    // The surface of the water above or below a point, if there is any.
    std::optional<WaterPoint> water(glm::vec3 point);

    // These do nothing for entities without a moving body.
    glm::vec3 velocity(Entity entity);
    void set_velocity(Entity entity, glm::vec3 velocity);
    // In radians per second around each world axis.
    glm::vec3 angular_velocity(Entity entity);
    void set_angular_velocity(Entity entity, glm::vec3 velocity);
    // At a point in the world, or at the center of mass.
    void push(Entity entity, glm::vec3 impulse, std::optional<glm::vec3> point = {});
    void spin(Entity entity, glm::vec3 impulse);

    // Nothing if the entity is not a vehicle.
    std::optional<VehicleState> vehicle(Entity entity);
    // Nothing if the entity has no working joint.
    std::optional<JointState> joint(Entity entity);

    // Bodies and joints for extensions, which can also add some that are no entities. For
    // everything above, those belong to the entity that they were added to.
    Bodies& for_extensions();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiln
