#include "kiln/sim/physics.h"

// Jolt.h must come before every other Jolt header.
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <map>

namespace kiln {
namespace {

constexpr JPH::ObjectLayer kFixedLayer = 0;
constexpr JPH::ObjectLayer kMovingLayer = 1;

void initialize_jolt() {
    // Jolt keeps global state, so this runs once per process.
    static const bool ready = [] {
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
        return true;
    }();
    static_cast<void>(ready);
}

class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer));
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return layer.GetValue() == kFixedLayer ? "fixed" : "moving";
    }
#endif
};

// Two fixed bodies never need to be tested against each other.
class BroadPhaseFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
        return a == kMovingLayer || b.GetValue() == kMovingLayer;
    }
};
class PairFilter final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        return a == kMovingLayer || b == kMovingLayer;
    }
};

uint64_t pack(Entity entity) {
    return uint64_t{entity.generation} << 32 | entity.index;
}
Entity unpack(uint64_t packed) {
    return {static_cast<uint32_t>(packed), static_cast<uint32_t>(packed >> 32)};
}

class ContactRecorder final : public JPH::ContactListener {
public:
    void OnContactAdded(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold&,
                        JPH::ContactSettings&) override {
        pairs.emplace_back(std::minmax(a.GetUserData(), b.GetUserData()));
    }
    std::vector<std::pair<uint64_t, uint64_t>> pairs;
};

JPH::Vec3 to_jolt(glm::vec3 v) {
    return {v.x, v.y, v.z};
}
JPH::Quat to_jolt(glm::quat q) {
    return JPH::Quat(q.x, q.y, q.z, q.w).Normalized();
}
glm::vec3 to_glm(JPH::Vec3 v) {
    return {v.GetX(), v.GetY(), v.GetZ()};
}
glm::quat to_glm(JPH::Quat q) {
    return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ());
}

struct Pose {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};

    bool operator==(const Pose&) const = default;
};

Pose decompose(const glm::mat4& matrix) {
    Pose pose;
    pose.position = glm::vec3(matrix[3]);
    glm::mat3 axes(matrix);
    for (int i = 0; i < 3; ++i) {
        pose.scale[i] = std::max(glm::length(axes[i]), 1e-6f);
        axes[i] /= pose.scale[i];
    }
    if (glm::determinant(axes) < 0.0f) axes[0] = -axes[0];
    pose.rotation = glm::normalize(glm::quat_cast(axes));
    return pose;
}

JPH::ShapeRefC make_shape(const Collider& collider, glm::vec3 scale) {
    constexpr float kSmallest = 0.001f;
    const float widest = std::max({scale.x, scale.y, scale.z});
    if (collider.shape == ColliderShape::kSphere) {
        return new JPH::SphereShape(std::max(collider.radius * widest, kSmallest));
    }
    if (collider.shape == ColliderShape::kCapsule) {
        const float radius = std::max(collider.radius * std::max(scale.x, scale.z), kSmallest);
        const float half = collider.height * scale.y * 0.5f - radius;
        if (half <= kSmallest) return new JPH::SphereShape(radius);
        return new JPH::CapsuleShape(half, radius);
    }
    const glm::vec3 half = glm::max(collider.size * scale * 0.5f, glm::vec3(kSmallest));
    const float rounding =
        std::min(JPH::cDefaultConvexRadius, 0.5f * std::min({half.x, half.y, half.z}));
    return new JPH::BoxShape(to_jolt(half), rounding);
}

}  // namespace

struct Physics::Impl {
    struct BodyRecord {
        JPH::BodyID id;
        Collider collider;
        RigidBody body;
        Pose pose;
        Transform written;
    };

    explicit Impl(World& scene)
        : world(scene), temporary(16 * 1024 * 1024), jobs(JPH::cMaxPhysicsJobs) {
        constexpr JPH::uint kMaxBodies = 16384;
        constexpr JPH::uint kMaxPairs = 32768;
        constexpr JPH::uint kMaxContacts = 16384;
        system.Init(kMaxBodies, 0, kMaxPairs, kMaxContacts, layers, broad_phase_filter,
                    pair_filter);
        system.SetContactListener(&contacts);
    }

    JPH::BodyInterface& bodies() { return system.GetBodyInterfaceNoLock(); }
    void remove(const BodyRecord& record) {
        bodies().RemoveBody(record.id);
        bodies().DestroyBody(record.id);
    }
    void sync_bodies(float dt);
    void write_transforms();
    BodyRecord* moving(Entity entity);

    World& world;
    BroadPhaseLayers layers;
    BroadPhaseFilter broad_phase_filter;
    PairFilter pair_filter;
    ContactRecorder contacts;
    JPH::TempAllocatorImpl temporary;
    // One thread keeps the order of contact events, and so scripts, the same on every run.
    JPH::JobSystemSingleThreaded jobs;
    JPH::PhysicsSystem system;
    std::map<uint64_t, BodyRecord> records;
};

void Physics::Impl::sync_bodies(float dt) {
    for (auto it = records.begin(); it != records.end();) {
        const Entity entity = unpack(it->first);
        if (world.get<Collider>(entity) != nullptr) {
            ++it;
            continue;
        }
        remove(it->second);
        it = records.erase(it);
    }
    for (const Entity entity : world.with<Collider>()) {
        const Collider& collider = *world.get<Collider>(entity);
        const RigidBody* component = world.get<RigidBody>(entity);
        RigidBody body;
        body.type = BodyType::kStatic;
        if (component != nullptr) body = *component;
        const Pose pose = decompose(world.world_matrix(entity));
        const uint64_t key = pack(entity);
        auto found = records.find(key);

        glm::vec3 velocity(0.0f);
        if (found != records.end() &&
            (found->second.collider != collider || found->second.body != body ||
             found->second.pose.scale != pose.scale)) {
            velocity = to_glm(bodies().GetLinearVelocity(found->second.id));
            remove(found->second);
            records.erase(found);
            found = records.end();
        }
        if (found == records.end()) {
            const JPH::EMotionType motion =
                body.type == BodyType::kDynamic     ? JPH::EMotionType::Dynamic
                : body.type == BodyType::kKinematic ? JPH::EMotionType::Kinematic
                                                    : JPH::EMotionType::Static;
            JPH::BodyCreationSettings settings(
                make_shape(collider, pose.scale), to_jolt(pose.position), to_jolt(pose.rotation),
                motion, body.type == BodyType::kStatic ? kFixedLayer : kMovingLayer);
            settings.mUserData = key;
            settings.mIsSensor = collider.sensor;
            settings.mFriction = collider.friction;
            settings.mRestitution = collider.bounce;
            settings.mGravityFactor = body.gravity;
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = body.mass;
            if (body.lock_rotation) {
                settings.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX |
                                        JPH::EAllowedDOFs::TranslationY |
                                        JPH::EAllowedDOFs::TranslationZ;
            }
            if (body.type != BodyType::kStatic) settings.mLinearVelocity = to_jolt(velocity);
            const JPH::BodyID id = bodies().CreateAndAddBody(settings, JPH::EActivation::Activate);
            if (id.IsInvalid()) continue;  // The body limit is reached.
            const Transform* transform = world.get<Transform>(entity);
            records[key] = {id, collider, body, pose,
                            transform != nullptr ? *transform : Transform{}};
            continue;
        }
        BodyRecord& record = found->second;
        if (body.type == BodyType::kKinematic) {
            bodies().MoveKinematic(record.id, to_jolt(pose.position), to_jolt(pose.rotation), dt);
        } else if (body.type == BodyType::kStatic) {
            if (pose != record.pose) {
                bodies().SetPositionAndRotation(record.id, to_jolt(pose.position),
                                                to_jolt(pose.rotation),
                                                JPH::EActivation::DontActivate);
            }
        } else {
            // Only a script can have changed the transform since it was last written.
            const Transform* transform = world.get<Transform>(entity);
            if (transform != nullptr && *transform != record.written) {
                bodies().SetPositionAndRotation(record.id, to_jolt(pose.position),
                                                to_jolt(pose.rotation), JPH::EActivation::Activate);
            }
        }
        record.pose = pose;
    }
}

void Physics::Impl::write_transforms() {
    for (auto& [key, record] : records) {
        if (record.body.type != BodyType::kDynamic) continue;
        const Entity entity = unpack(key);
        JPH::RVec3 position;
        JPH::Quat rotation;
        bodies().GetPositionAndRotation(record.id, position, rotation);
        glm::vec3 local_position = to_glm(position);
        glm::quat local_rotation = to_glm(rotation);
        const Entity parent = world.parent(entity);
        if (world.alive(parent)) {
            const glm::mat4 above = world.world_matrix(parent);
            local_position = glm::vec3(glm::inverse(above) * glm::vec4(local_position, 1.0f));
            local_rotation = glm::inverse(decompose(above).rotation) * local_rotation;
        }
        Transform& transform = world.add<Transform>(entity);
        transform.position = local_position;
        transform.rotation = glm::degrees(glm::eulerAngles(local_rotation));
        record.written = transform;
    }
}

Physics::Impl::BodyRecord* Physics::Impl::moving(Entity entity) {
    const auto found = records.find(pack(entity));
    if (found == records.end() || found->second.body.type == BodyType::kStatic) return nullptr;
    return &found->second;
}

Physics::Physics(World& world) {
    initialize_jolt();
    impl_ = std::make_unique<Impl>(world);
    // Bodies exist from the start, so scripts can cast rays and set velocities on the first tick.
    impl_->sync_bodies(1.0f);
}

Physics::~Physics() {
    for (const auto& [key, record] : impl_->records) impl_->remove(record);
}

std::vector<std::pair<Entity, Entity>> Physics::step(float dt) {
    impl_->sync_bodies(dt);
    impl_->contacts.pairs.clear();
    impl_->system.Update(dt, 1, &impl_->temporary, &impl_->jobs);
    impl_->write_transforms();

    auto& pairs = impl_->contacts.pairs;
    std::sort(pairs.begin(), pairs.end());
    pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
    std::vector<std::pair<Entity, Entity>> touching;
    for (const auto& [a, b] : pairs) touching.emplace_back(unpack(a), unpack(b));
    return touching;
}

std::optional<RayHit> Physics::raycast(glm::vec3 origin, glm::vec3 direction, float max_distance) {
    const float length = glm::length(direction);
    if (length < 1e-6f || max_distance <= 0.0f) return std::nullopt;
    const glm::vec3 reach = direction / length * max_distance;
    const JPH::RRayCast ray(to_jolt(origin), to_jolt(reach));
    JPH::RayCastResult hit;
    if (!impl_->system.GetNarrowPhaseQueryNoLock().CastRay(ray, hit)) return std::nullopt;
    return RayHit{unpack(impl_->bodies().GetUserData(hit.mBodyID)), origin + reach * hit.mFraction,
                  max_distance * hit.mFraction};
}

glm::vec3 Physics::velocity(Entity entity) {
    const Impl::BodyRecord* record = impl_->moving(entity);
    return record != nullptr ? to_glm(impl_->bodies().GetLinearVelocity(record->id))
                             : glm::vec3(0.0f);
}

void Physics::set_velocity(Entity entity, glm::vec3 velocity) {
    if (const Impl::BodyRecord* record = impl_->moving(entity)) {
        impl_->bodies().SetLinearVelocity(record->id, to_jolt(velocity));
    }
}

void Physics::push(Entity entity, glm::vec3 impulse) {
    if (const Impl::BodyRecord* record = impl_->moving(entity)) {
        impl_->bodies().AddImpulse(record->id, to_jolt(impulse));
    }
}

}  // namespace kiln
