#pragma once

#include <functional>
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <typeindex>
#include <vector>

#include "kiln/scene/component_storage.h"
#include "kiln/scene/struct_type.h"

namespace kiln {

struct Transform {
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f};
    glm::vec3 scale{1.0f};

    bool operator==(const Transform&) const = default;
    glm::mat4 matrix() const;
};

struct Camera {
    float fov = 60.0f;
    float near_plane = 0.1f;
    float far_plane = 1000.0f;
    float exposure = 0.0f;
};

struct Mesh {
    std::string source;
    std::string material;
};

enum class LightType { kDirectional, kPoint, kSpot };

struct Light {
    LightType type = LightType::kDirectional;
    glm::vec3 color{1.0f};
    float intensity = 1.0f;
    float range = 10.0f;
    float inner_angle = 20.0f;
    float outer_angle = 30.0f;
};

// Light that arrives equally from every direction, and fills the background.
struct Environment {
    glm::vec3 color{1.0f};
    float intensity = 1.0f;
};

enum class ColliderShape { kBox, kSphere, kCapsule };

struct Collider {
    ColliderShape shape = ColliderShape::kBox;
    glm::vec3 size{1.0f};
    float radius = 0.5f;
    float height = 2.0f;
    float friction = 0.5f;
    float bounce = 0.0f;
    bool sensor = false;

    bool operator==(const Collider&) const = default;
};

enum class BodyType { kDynamic, kKinematic, kStatic };

struct RigidBody {
    BodyType type = BodyType::kDynamic;
    float mass = 1.0f;
    float gravity = 1.0f;
    bool lock_rotation = false;

    bool operator==(const RigidBody&) const = default;
};

struct Script {
    std::string source;
};

struct ComponentType {
    StructType layout;
    std::type_index id;
    std::function<std::unique_ptr<ComponentStorageBase>()> make_storage;
};

// Every component type, in the order components are written to scene files.
const std::vector<ComponentType>& component_types();
const ComponentType* find_component_type(const std::string& name);
std::vector<std::string> component_names();

// Mesh sources that are built in rather than loaded from a file.
const std::vector<std::string>& builtin_meshes();

}  // namespace kiln
