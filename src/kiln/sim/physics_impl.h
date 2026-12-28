#pragma once

// What physics.cpp and physics_extensions.cpp share. Only for those two, because the headers of
// Jolt are large.

#include "kiln/sim/physics.h"

// Jolt.h must come before every other Jolt header.
#include <Jolt/Jolt.h>

#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/Shape/SubShapeIDPair.h>
#include <Jolt/Physics/Constraints/SixDOFConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>

#include <algorithm>
#include <glm/gtc/quaternion.hpp>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "kiln/scene/running_extensions.h"

namespace kiln {
namespace jolt {

// A layer says what a body is, and what it touches: 0 to 7 is still, 8 to 15 is driven, and 16 to
// 23 is loose. The rest is the sum of the kiln_kind of what it touches.
constexpr uint32_t kMovingKinds = KILN_DRIVEN | KILN_LOOSE;
constexpr uint32_t kAllKinds = KILN_STILL | kMovingKinds;

constexpr JPH::ObjectLayer layer_of(kiln_kind kind, uint32_t touches) {
    const uint32_t group = kind == KILN_STILL ? 0 : kind == KILN_DRIVEN ? 1 : 2;
    return static_cast<JPH::ObjectLayer>(group * 8 + (touches & kAllKinds));
}
constexpr uint32_t kind_in(JPH::ObjectLayer layer) {
    return 1u << (layer / 8);
}
constexpr uint32_t touches_in(JPH::ObjectLayer layer) {
    return layer % 8;
}
// Two still bodies never need to be tested against each other.
constexpr JPH::ObjectLayer kStillLayer = layer_of(KILN_STILL, kMovingKinds);
constexpr JPH::ObjectLayer kDrivenLayer = layer_of(KILN_DRIVEN, kAllKinds);
constexpr JPH::ObjectLayer kLooseLayer = layer_of(KILN_LOOSE, kAllKinds);

class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
public:
    static constexpr JPH::BroadPhaseLayer kStill{0};
    static constexpr JPH::BroadPhaseLayer kMoving{1};

    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return kind_in(layer) == KILN_STILL ? kStill : kMoving;
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return layer == kStill ? "still" : "moving";
    }
#endif
};
class BroadPhaseFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
        const uint32_t kinds = b == BroadPhaseLayers::kStill ? uint32_t{KILN_STILL} : kMovingKinds;
        return (touches_in(a) & kinds) != 0;
    }
};
class PairFilter final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        return (touches_in(a) & kind_in(b)) != 0 && (touches_in(b) & kind_in(a)) != 0;
    }
};

// Bodies are known by a key: that of their entity, or one with the highest bit for those that
// extensions have added.
constexpr uint64_t kAdded = uint64_t{1} << 63;

inline uint64_t pack(Entity entity) {
    return uint64_t{entity.generation} << 32 | entity.index;
}
inline Entity unpack(uint64_t packed) {
    return {static_cast<uint32_t>(packed), static_cast<uint32_t>(packed >> 32)};
}

class ContactRecorder final : public JPH::ContactListener {
public:
    struct Record {
        uint64_t a;
        uint64_t b;
        glm::vec3 point;
        float speed;
    };
    // One place where two bodies touch, also if they did so before.
    struct Touch {
        JPH::SubShapeIDPair place;
        uint64_t a;
        uint64_t b;
        glm::vec3 point;
        glm::vec3 normal;  // from a to b
        glm::vec3 a_velocity;
        glm::vec3 b_velocity;
        glm::vec3 impulse;  // on b
    };
    // Whose body it is, if an extension has added it.
    struct Owner {
        Entity entity;
        bool touches_own = false;
    };

    void OnContactAdded(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& where,
                        JPH::ContactSettings& settings) override;
    void OnContactPersisted(const JPH::Body& a, const JPH::Body& b,
                            const JPH::ContactManifold& where,
                            JPH::ContactSettings& settings) override;
    JPH::ValidateResult OnContactValidate(const JPH::Body& a, const JPH::Body& b, JPH::RVec3Arg,
                                          const JPH::CollideShapeResult&) override;

    Entity entity_of(uint64_t key) const;
    // Two bodies that are held together overlap where they meet. Several joints can do that.
    void join(uint64_t a, uint64_t b) { joined_.insert(std::minmax(a, b)); }
    void part(uint64_t a, uint64_t b) {
        const auto found = joined_.find(std::minmax(a, b));
        if (found != joined_.end()) joined_.erase(found);
    }

    std::vector<Record> records;
    std::vector<Touch> touches;
    bool keeps_touches = false;
    // Pairs that an extension wants to pass through each other.
    std::set<std::pair<uint64_t, uint64_t>> ignored;
    std::unordered_map<uint64_t, Owner> owners;

private:
    std::multiset<std::pair<uint64_t, uint64_t>> joined_;
};

inline JPH::Vec3 to_jolt(glm::vec3 v) {
    return {v.x, v.y, v.z};
}
inline JPH::Quat to_jolt(glm::quat q) {
    return JPH::Quat(q.x, q.y, q.z, q.w).Normalized();
}
inline glm::vec3 to_glm(JPH::Vec3 v) {
    return {v.GetX(), v.GetY(), v.GetZ()};
}
inline glm::quat to_glm(JPH::Quat q) {
    return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ());
}

struct Pose {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};

    bool operator==(const Pose&) const = default;
};
Pose decompose(const glm::mat4& matrix);

JPH::ShapeRefC make_simple_shape(const Collider& collider, glm::vec3 scale);

}  // namespace jolt

struct Physics::Impl final : Bodies {
    using Pose = jolt::Pose;

    // A collider that belongs to the body of a parent.
    struct Part {
        Collider collider;
        std::string mesh;
        glm::mat4 place{1.0f};  // relative to that parent, whose movement does not change it

        bool operator==(const Part&) const = default;
    };
    struct BodyRecord {
        JPH::BodyID id;
        Collider collider;
        std::vector<Part> parts;
        RigidBody body;
        Pose pose;
        Transform written;
        JPH::Ref<JPH::VehicleConstraint> vehicle = {};
        Vehicle::Setup setup = {};
        std::vector<std::pair<Entity, Wheel>> wheels = {};
        // Where each wheel is when the car stands still. The suspension moves its transform.
        std::map<uint64_t, glm::vec3> rests = {};
    };
    // What an extension has added.
    struct AddedBody {
        JPH::BodyID id;
        kiln_handling handling{};
    };
    struct AddedJoint {
        kiln_joint made{};
        // Null while one of its bodies is made again.
        JPH::Ref<JPH::SixDOFConstraint> constraint = {};
    };
    struct JointRecord {
        Joint made;  // as it was when the constraint was made
        JPH::Ref<JPH::TwoBodyConstraint> constraint;
        JPH::BodyID body;
        JPH::BodyID other;  // invalid for the world
        uint64_t other_key = 0;
        // Where the body was relative to the other at the start, which is 0 for the joint.
        Pose rest;
    };
    // Corners and triangles of a mesh, before scaling.
    struct Triangles {
        std::vector<glm::vec3> corners;
        std::vector<uint32_t> indices;
    };

    Impl(World& scene, std::filesystem::path folder)
        : world(scene),
          root(std::move(folder)),
          temporary(16 * 1024 * 1024),
          jobs(JPH::cMaxPhysicsJobs) {
        constexpr JPH::uint kMaxBodies = 16384;
        constexpr JPH::uint kMaxPairs = 32768;
        constexpr JPH::uint kMaxContacts = 16384;
        system.Init(kMaxBodies, 0, kMaxPairs, kMaxContacts, layers, broad_phase_filter,
                    pair_filter);
        system.SetContactListener(&recorder);
    }

    JPH::BodyInterface& bodies() { return system.GetBodyInterfaceNoLock(); }
    void remove(BodyRecord& record) {
        remove_vehicle(record);
        for (auto& [key, joint] : joints) {
            if (joint.body == record.id || joint.other == record.id) release(key, joint);
        }
        release_added_joints(record.id);
        bodies().RemoveBody(record.id);
        bodies().DestroyBody(record.id);
    }
    void remove_vehicle(BodyRecord& record) {
        if (record.vehicle == nullptr) return;
        system.RemoveStepListener(record.vehicle);
        system.RemoveConstraint(record.vehicle);
        record.vehicle = nullptr;
    }
    // Lets go of a joint, but remembers where it was at the start.
    void release(uint64_t key, JointRecord& joint) {
        if (joint.constraint == nullptr) return;
        system.RemoveConstraint(joint.constraint);
        joint.constraint = nullptr;
        if (!joint.made.collide) recorder.part(key, joint.other_key);
    }
    void float_bodies(float dt);
    void sync_joints();
    void sync_joint(Entity entity, const Joint& joint);
    JPH::Ref<JPH::TwoBodyConstraint> make_joint(const Joint& joint, const Pose& rest,
                                                glm::vec3 scale, glm::vec3 other_scale,
                                                JPH::Body& other, JPH::Body& body);
    std::string mesh_of(Entity entity, const Collider& collider) const;
    const Triangles& triangles(const std::string& source);
    JPH::ShapeRefC make_shape(const Collider& collider, const std::string& mesh, glm::vec3 scale);
    JPH::ShapeRefC repeat_shape(const Collider& collider, const std::string& mesh, glm::vec3 scale,
                                const std::string& copies);
    JPH::ShapeRefC join_shapes(JPH::ShapeRefC own, const std::vector<Part>& body_parts,
                               glm::vec3 scale);
    void find_parts();
    // Whether physics has something to do with it.
    bool is_body(Entity entity) const {
        const Collider* collider = world.get<Collider>(entity);
        return (collider != nullptr && !collider->part) ||
               (world.get<RigidBody>(entity) != nullptr && parts.contains(jolt::pack(entity)));
    }
    void sync_vehicle(Entity entity, BodyRecord& record);
    void write_wheels(BodyRecord& record);
    void sync_bodies(float dt);
    void sync_body(Entity entity, float dt);
    void write_transforms();
    void write_transform(Entity entity, BodyRecord& record);
    // Also of an entity that a script has just made or changed. Null if it has no body.
    BodyRecord* record_of(Entity entity);
    BodyRecord* moving(Entity entity);

    // For extensions, in physics_extensions.cpp.
    void watch_contacts() override { recorder.keeps_touches = true; }
    uint64_t body(Entity entity) override;
    Result<uint64_t> add_body(const kiln_body& body) override;
    bool remove_body(uint64_t body) override;
    bool handle(uint64_t body, const kiln_handling& handling) override;
    bool facts(uint64_t body, kiln_body_facts& facts) override;
    bool read(uint64_t body, kiln_motion& motion) override;
    bool write(uint64_t body, const kiln_motion& motion) override;
    bool push(uint64_t body, const kiln_push& push) override;
    Result<uint64_t> add_joint(const kiln_joint& joint) override;
    bool remove_joint(uint64_t joint) override;
    bool drive(uint64_t joint, const kiln_drive& drive) override;
    bool ignore(uint64_t a, uint64_t b, bool ignored) override;
    const std::vector<kiln_contact>& contacts(uint64_t body) override;
    bool ray(glm::vec3 from, glm::vec3 to, const kiln_filter* filter, kiln_hit& hit) override;
    Result<bool> sweep(const kiln_solid& solid, glm::vec3 position, glm::quat rotation,
                       glm::vec3 motion, const kiln_filter* filter, kiln_hit& hit) override;
    kiln_walked walk(const kiln_walk& walk, float dt, const kiln_filter* filter) override;
    Result<std::vector<kiln_hit>> overlap(const kiln_solid& solid, glm::vec3 position,
                                          glm::quat rotation, const kiln_filter* filter) override;

    // The key and the Jolt body of a number that an extension uses. Null if it is gone.
    std::pair<uint64_t, JPH::Body*> find_body(uint64_t number);
    // Removes what belongs to entities that are gone, and holds on to bodies that were made again.
    void sync_added();
    void remove_added(uint64_t key);
    void release_added_joints(JPH::BodyID body);
    // Returns false if a body is gone.
    bool connect(AddedJoint& joint);
    void enable(AddedJoint& joint);
    void wake(const AddedJoint& joint);
    void release(AddedJoint& joint);
    void leave(JPH::BodyID id);
    void describe(const JPH::Body& body, kiln_hit& hit) const;
    void sort_contacts();

    World& world;
    Waters waters;
    std::filesystem::path root;
    std::vector<std::string> messages;
    std::map<std::string, Triangles> meshes;
    // Shapes of meshes are slow to make, so copies of an entity share them.
    std::map<std::tuple<std::string, ColliderShape, float, float, float>, JPH::ShapeRefC> shapes;
    jolt::BroadPhaseLayers layers;
    jolt::BroadPhaseFilter broad_phase_filter;
    jolt::PairFilter pair_filter;
    jolt::ContactRecorder recorder;
    JPH::TempAllocatorImpl temporary;
    // One thread keeps the order of contact events, and so scripts, the same on every run.
    JPH::JobSystemSingleThreaded jobs;
    JPH::PhysicsSystem system;
    std::map<uint64_t, BodyRecord> records;
    std::map<uint64_t, std::vector<Part>> parts;  // by the entity that has the body
    std::map<uint64_t, JointRecord> joints;
    std::map<uint64_t, AddedBody> added_bodies;
    std::map<uint64_t, AddedJoint> added_joints;
    uint64_t last_number = 0;
    // By the key of the body. Only made if an extension asks.
    std::unordered_map<uint64_t, std::vector<kiln_contact>> contact_lists;
    bool contacts_sorted = false;
};

}  // namespace kiln
