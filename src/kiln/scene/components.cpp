#include "kiln/scene/components.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace kiln {
namespace {

template <typename T>
ComponentType component(StructType layout) {
    return {std::move(layout), typeid(T), [] { return std::make_unique<ComponentStorage<T>>(); }};
}

std::vector<ComponentType> make_component_types() {
    std::vector<ComponentType> types;
    types.push_back(component<Transform>(
        StructBuilder<Transform>("transform",
                                 "Place in the world, relative to the parent. Y is up, -Z is "
                                 "forward, units are meters")
            .field(&Transform::position, "position", "Position in meters")
            .field(&Transform::rotation, "rotation", "Rotation in degrees around X, then Y, then Z")
            .field(&Transform::scale, "scale", "Scale factor per axis")
            .build()));
    types.push_back(component<Camera>(
        StructBuilder<Camera>("camera", "Renders the scene, looking along -Z")
            .field(&Camera::fov, "fov", "Vertical field of view in degrees",
                   {.min = 1.0f, .max = 179.0f})
            .field(&Camera::near_plane, "near", "Closest visible distance in meters",
                   {.min = 0.001f})
            .field(&Camera::far_plane, "far", "Farthest visible distance in meters", {.min = 0.01f})
            .field(&Camera::exposure, "exposure", "Brightness in stops: 1 doubles it, -1 halves it",
                   {.min = -20.0f, .max = 20.0f})
            .build()));
    types.push_back(
        component<Mesh>(StructBuilder<Mesh>("mesh", "Draws a mesh at the entity's transform")
                            .field(&Mesh::source, "source", "Built-in mesh: cube, sphere, or plane",
                                   {.required = true})
                            .field(&Mesh::material, "material",
                                   "Path of a .material.json file. Empty uses the default material")
                            .build()));
    types.push_back(component<Light>(
        StructBuilder<Light>("light",
                             "Lights the scene. Directional and spot lights shine along -Z")
            .choice(&Light::type, "type", {"directional", "point", "spot"}, "Kind of light")
            .field(&Light::color, "color", "Linear RGB color, each 0 to 1",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Light::intensity, "intensity",
                   "Brightness: lux for directional lights, candela for point and spot lights",
                   {.min = 0.0f})
            .field(&Light::range, "range", "Distance in meters where point and spot lights end",
                   {.min = 0.001f})
            .field(&Light::inner_angle, "inner_angle",
                   "Spot light: degrees from the center to where it starts to fade",
                   {.min = 0.0f, .max = 89.0f})
            .field(&Light::outer_angle, "outer_angle",
                   "Spot light: degrees from the center to where it ends",
                   {.min = 0.1f, .max = 89.0f})
            .build()));
    types.push_back(component<Environment>(
        StructBuilder<Environment>("environment",
                                   "Light from every direction, also shown as the background")
            .field(&Environment::color, "color", "Linear RGB color, each 0 to 1",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Environment::intensity, "intensity", "Brightness in nits", {.min = 0.0f})
            .build()));
    types.push_back(component<Collider>(
        StructBuilder<Collider>("collider",
                                "Physical shape, scaled by the transform. Does not move unless the "
                                "entity also has a rigid_body")
            .choice(&Collider::shape, "shape", {"box", "sphere", "capsule"}, "Kind of shape")
            .field(&Collider::size, "size", "Box: full size in meters", {.min = 0.0f})
            .field(&Collider::radius, "radius", "Sphere and capsule: radius in meters",
                   {.min = 0.001f})
            .field(&Collider::height, "height", "Capsule: full height in meters, along Y",
                   {.min = 0.001f})
            .field(&Collider::friction, "friction", "0 slides freely, 1 grips", {.min = 0.0f})
            .field(&Collider::bounce, "bounce", "0 does not bounce, 1 keeps all speed",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Collider::sensor, "sensor", "Reports collisions without blocking anything")
            .build()));
    types.push_back(component<RigidBody>(
        StructBuilder<RigidBody>("rigid_body", "Makes an entity with a collider move")
            .choice(&RigidBody::type, "type", {"dynamic", "kinematic", "static"},
                    "dynamic: moved by forces. kinematic: moved by scripts, pushes others")
            .field(&RigidBody::mass, "mass", "Mass in kilograms", {.min = 0.001f})
            .field(&RigidBody::gravity, "gravity", "How strongly gravity pulls: 0 floats")
            .field(&RigidBody::lock_rotation, "lock_rotation", "Keeps the body from turning")
            .build()));
    types.push_back(component<Script>(
        StructBuilder<Script>("script", "Runs a Lua script for this entity")
            .field(&Script::source, "source", "Path of a .lua file", {.required = true})
            .build()));
    return types;
}

}  // namespace

glm::mat4 Transform::matrix() const {
    const glm::mat4 moved = glm::translate(glm::mat4(1.0f), position);
    const glm::mat4 rotated = moved * glm::mat4_cast(glm::quat(glm::radians(rotation)));
    return glm::scale(rotated, scale);
}

const std::vector<ComponentType>& component_types() {
    static const std::vector<ComponentType> types = make_component_types();
    return types;
}

const ComponentType* find_component_type(const std::string& name) {
    for (const ComponentType& type : component_types()) {
        if (type.layout.name == name) return &type;
    }
    return nullptr;
}

std::vector<std::string> component_names() {
    std::vector<std::string> names;
    for (const ComponentType& type : component_types()) names.push_back(type.layout.name);
    return names;
}

const std::vector<std::string>& builtin_meshes() {
    static const std::vector<std::string> names = {"cube", "sphere", "plane"};
    return names;
}

}  // namespace kiln
