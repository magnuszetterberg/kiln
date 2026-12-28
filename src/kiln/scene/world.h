#pragma once

#include <compare>
#include <cstdint>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/core/result.h"
#include "kiln/scene/component_storage.h"
#include "kiln/scene/components.h"

namespace kiln {

// Refers to an entity. Stays safe to use after the entity is destroyed.
struct Entity {
    uint32_t index = UINT32_MAX;
    uint32_t generation = 0;

    auto operator<=>(const Entity&) const = default;
};

// One particle, ready to draw.
struct Sprite {
    glm::vec3 position{0.0f};
    glm::vec3 motion{0.0f};  // how far it is stretched, in meters
    float size = 0.0f;
    glm::vec3 color{1.0f};
    float opacity = 1.0f;
    uint32_t seed = 0;
    glm::vec3 step{0.0f};  // how far it moved in the last tick
};
struct SpriteBatch {
    ParticleLook look = ParticleLook::kSmoke;
    std::string image;
    float glow = 0.0f;
    std::vector<Sprite> sprites;
    Entity emitter = {};
};

// All entities and their components. Component pointers are valid until a component of the same
// type is added or removed.
class World {
public:
    // Without component types, it has those of Kiln itself.
    explicit World(ComponentTypes types = nullptr);

    const ComponentTypes& component_types() const { return types_; }
    // Null if there is no such component.
    const ComponentType* find_component_type(const std::string& name) const;
    std::vector<std::string> component_names() const;

    // Names are unique within a world.
    Result<Entity> create(const std::string& name);
    // Also destroys the entity's children.
    void destroy(Entity entity);
    bool alive(Entity entity) const;

    // An entity that is not alive if there is no such name.
    Entity find(const std::string& name) const;
    const std::string& name(Entity entity) const;
    std::vector<std::string> names() const;
    // In creation order.
    std::vector<Entity> entities() const;

    // Remembers that an entity was made from a prefab file, and which fields were changed, so that
    // saving can write that instead of all components.
    struct PrefabUse {
        std::string path;
        Json changes;
    };
    void set_prefab(Entity entity, PrefabUse use);
    const PrefabUse* prefab(Entity entity) const;
    // Marks an entity that only exists because its parent was made from a prefab.
    void set_part_of_prefab(Entity entity);
    bool part_of_prefab(Entity entity) const;

    // Where the binds of an animated entity's skeleton have moved, for drawing. Null without one.
    using Pose = std::shared_ptr<const std::vector<glm::mat4>>;
    void set_pose(Entity entity, Pose pose);
    Pose pose(Entity entity) const;
    // Weights of blend shapes, from an animation or an extension.
    struct AnimatedShapes {
        std::shared_ptr<const std::vector<std::string>> names;  // sorted
        std::vector<float> weights;                             // one for each
        // If not, those of the mesh component go before them.
        bool is_final = false;

        // Null if there is no such shape.
        const float* find(const std::string& name) const;
    };
    using ShapeWeights = std::shared_ptr<const AnimatedShapes>;
    void set_shapes(Entity entity, ShapeWeights shapes);
    ShapeWeights shapes(Entity entity) const;

    // Seconds since the game started, for things that move by themselves, such as water.
    void set_time(double time) { time_ = time; }
    double time() const { return time_; }

    // A cut to another view, as in films. The next picture must not be mixed with those before.
    void cut() { ++cuts_; }
    uint64_t cuts() const { return cuts_; }

    // Particles to draw. Their emitters may be gone.
    void clear_sprites() { sprites_.clear(); }
    void add_sprites(SpriteBatch batch) { sprites_.push_back(std::move(batch)); }
    const std::vector<SpriteBatch>& sprites() const { return sprites_; }

    // Fails if the parent is the entity itself or one of its descendants.
    bool set_parent(Entity child, Entity parent);
    Entity parent(Entity entity) const;
    glm::mat4 world_matrix(Entity entity) const;

    // Pictures are drawn between ticks. A blend of 0 makes world_matrix return where things were
    // when keep_transforms was last called, 1 where they are now, and 0.5 the middle.
    void keep_transforms();
    void set_blend(float blend) { blend_ = blend; }
    float blend() const { return blend_; }

    void* add(const ComponentType& type, Entity entity);
    void* get(const ComponentType& type, Entity entity) const;
    void remove(const ComponentType& type, Entity entity);

    template <typename T>
    T& add(Entity entity) {
        return *static_cast<T*>(storage<T>().add(entity.index));
    }
    template <typename T>
    T* get(Entity entity) const {
        return alive(entity) ? static_cast<T*>(storage<T>().get(entity.index)) : nullptr;
    }
    // Entities that have this component.
    std::vector<Entity> with(const ComponentType& type) const;
    template <typename T>
    std::vector<Entity> with() const {
        return handles(storage<T>().owners());
    }

private:
    struct Slot {
        uint32_t generation = 0;
        bool alive = false;
        uint64_t order = 0;
        std::string name;
        Entity parent;
        std::shared_ptr<const PrefabUse> prefab;
        bool part_of_prefab = false;
        Pose pose;
        ShapeWeights shapes;
        std::optional<Transform> kept;
    };

    template <typename T>
    ComponentStorage<T>& storage() const {
        return static_cast<ComponentStorage<T>&>(*storages_.at(&component_id<T>));
    }

    std::vector<Entity> handles(const std::vector<uint32_t>& indices) const;

    ComponentTypes types_;
    std::vector<Slot> slots_;
    std::vector<SpriteBatch> sprites_;
    double time_ = 0.0;
    uint64_t cuts_ = 0;
    float blend_ = 1.0f;
    std::vector<uint32_t> free_;
    uint64_t next_order_ = 0;
    std::map<std::string, Entity> by_name_;
    std::unordered_map<const void*, std::unique_ptr<ComponentStorageBase>> storages_;
};

// Whether the entity has a collider of its own, or moves the ones below it.
bool has_body(const World& world, Entity entity);

// The nearest entity with a body, beginning with this one. Not alive if there is none.
Entity body_of(const World& world, Entity entity);

// The entity that a joint holds on to: the named one, which in a copy of a prefab is the one of the
// same copy, or else the nearest parent with a body. Not alive if there is none.
Entity joint_partner(const World& world, Entity entity, const Joint& joint);

// The camera that the player looks through: the first one that is not a robot's, if there is one.
// Not alive if there is no camera.
Entity main_camera(const World& world);

}  // namespace kiln
