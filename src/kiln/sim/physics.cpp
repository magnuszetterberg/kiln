#include "kiln/sim/physics.h"

// Jolt.h must come before every other Jolt header.
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <tuple>
#include <utility>

#include "kiln/assets/copies.h"
#include "kiln/assets/geometry.h"
#include "kiln/assets/model.h"
#include "kiln/assets/terrain.h"
#include "kiln/sim/physics_impl.h"

namespace kiln {

using namespace jolt;

namespace {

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

// The scale is taken out of a matrix, so turning a body changes the last digits of it.
bool same_scale(glm::vec3 a, glm::vec3 b) {
    return glm::all(glm::lessThanEqual(glm::abs(a - b), 1e-4f * glm::abs(a)));
}

JPH::ShapeSettings::ShapeResult make_terrain_shape(const Terrain& terrain, glm::vec3 scale) {
    // The number of points must be a multiple of the block size, so some do not collide.
    constexpr uint32_t kBlock = 4;
    const uint32_t points = (terrain.points + kBlock - 1) / kBlock * kBlock;
    std::vector<float> heights(size_t{points} * points,
                               JPH::HeightFieldShapeConstants::cNoCollisionValue);
    for (uint32_t z = 0; z < terrain.points; ++z) {
        for (uint32_t x = 0; x < terrain.points; ++x) {
            heights[size_t{z} * points + x] = terrain.height(x, z);
        }
    }
    const glm::vec3 size = terrain.size * scale;
    const float last = static_cast<float>(terrain.points - 1);
    JPH::HeightFieldShapeSettings settings(
        heights.data(), JPH::Vec3(-0.5f * size.x, 0.0f, -0.5f * size.z),
        JPH::Vec3(size.x / last, scale.y, size.z / last), points);
    settings.mBlockSize = kBlock;
    // Enough steps that the ground is never noticeably beside where it is drawn.
    settings.mBitsPerSample = 8;
    return settings.Create();
}

}  // namespace

namespace jolt {

namespace {

ContactRecorder::Touch touch_of(const JPH::Body& a, const JPH::Body& b,
                                const JPH::ContactManifold& where,
                                const JPH::ContactSettings& settings) {
    JPH::Vec3 middle = JPH::Vec3::sZero();
    for (const JPH::Vec3 point : where.mRelativeContactPointsOn1) middle += point;
    middle /= static_cast<float>(where.mRelativeContactPointsOn1.size());
    const JPH::RVec3 point = where.mBaseOffset + middle;
    const JPH::Vec3 normal = where.mWorldSpaceNormal;
    const JPH::Vec3 a_velocity = a.GetPointVelocity(point);
    const JPH::Vec3 b_velocity = b.GetPointVelocity(point);
    // What stops the two at this point, if nothing else touches them. The real impulse is only
    // known after the step, and never for bodies that were too fast to touch in the usual way.
    const auto weakness = [&](const JPH::Body& body) {
        if (!body.IsDynamic()) return 0.0f;
        const JPH::MotionProperties& motion = *body.GetMotionProperties();
        const JPH::Vec3 lever = (point - body.GetCenterOfMassPosition()).Cross(normal);
        return motion.GetInverseMass() + lever.Dot(body.GetInverseInertia().Multiply3x3(lever));
    };
    const float closing = (a_velocity - b_velocity).Dot(normal);
    const float sum = weakness(a) + weakness(b);
    const float impulse = closing > 0.0f && sum > 0.0f
                              ? closing * (1.0f + settings.mCombinedRestitution) / sum
                              : 0.0f;
    return {{a.GetID(), where.mSubShapeID1, b.GetID(), where.mSubShapeID2},
            a.GetUserData(),
            b.GetUserData(),
            to_glm(JPH::Vec3(point)),
            to_glm(normal),
            to_glm(a_velocity),
            to_glm(b_velocity),
            to_glm(impulse * normal)};
}

}  // namespace

void ContactRecorder::OnContactAdded(const JPH::Body& a, const JPH::Body& b,
                                     const JPH::ContactManifold& where,
                                     JPH::ContactSettings& settings) {
    const JPH::RVec3 point = where.GetWorldSpaceContactPointOn1(0);
    const JPH::Vec3 speed = a.GetPointVelocity(point) - b.GetPointVelocity(point);
    // Scripts know entities, and not which of their bodies it was.
    const auto [low, high] =
        std::minmax({pack(entity_of(a.GetUserData())), pack(entity_of(b.GetUserData()))});
    if (low != high) {
        records.push_back({low, high, glm::vec3(point.GetX(), point.GetY(), point.GetZ()),
                           std::abs(speed.Dot(where.mWorldSpaceNormal))});
    }
    OnContactPersisted(a, b, where, settings);
}

void ContactRecorder::OnContactPersisted(const JPH::Body& a, const JPH::Body& b,
                                         const JPH::ContactManifold& where,
                                         JPH::ContactSettings& settings) {
    if (!keeps_touches || settings.mIsSensor) return;
    touches.push_back(touch_of(a, b, where, settings));
}

JPH::ValidateResult ContactRecorder::OnContactValidate(const JPH::Body& a, const JPH::Body& b,
                                                       JPH::RVec3Arg,
                                                       const JPH::CollideShapeResult&) {
    const std::pair<uint64_t, uint64_t> pair = std::minmax(a.GetUserData(), b.GetUserData());
    bool apart = joined_.contains(pair) || ignored.contains(pair);
    // The higher key is that of an added body, if there is one.
    if (!apart && pair.second >= kAdded) {
        const Owner& second = owners.at(pair.second);
        const auto first = owners.find(pair.first);
        apart = entity_of(pair.first) == second.entity &&
                (first == owners.end() || !first->second.touches_own || !second.touches_own);
    }
    return apart ? JPH::ValidateResult::RejectAllContactsForThisBodyPair
                 : JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
}

Entity ContactRecorder::entity_of(uint64_t key) const {
    if (key < kAdded) return unpack(key);
    const auto owner = owners.find(key);
    return owner != owners.end() ? owner->second.entity : Entity{};
}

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

JPH::ShapeRefC make_simple_shape(const Collider& collider, glm::vec3 scale) {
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
    if (collider.shape == ColliderShape::kCylinder) {
        const float radius = std::max(collider.radius * std::max(scale.x, scale.z), kSmallest);
        const float half = std::max(collider.height * scale.y * 0.5f, kSmallest);
        return new JPH::CylinderShape(
            half, radius, std::min({JPH::cDefaultConvexRadius, 0.5f * half, 0.5f * radius}));
    }
    const glm::vec3 half = glm::max(collider.size * scale * 0.5f, glm::vec3(kSmallest));
    const float rounding =
        std::min(JPH::cDefaultConvexRadius, 0.5f * std::min({half.x, half.y, half.z}));
    return new JPH::BoxShape(to_jolt(half), rounding);
}

}  // namespace jolt

std::string Physics::Impl::mesh_of(Entity entity, const Collider& collider) const {
    if (collider.shape != ColliderShape::kMesh && collider.shape != ColliderShape::kHull) return {};
    if (!collider.source.empty()) return collider.source;
    const Mesh* mesh = world.get<Mesh>(entity);
    return mesh != nullptr ? mesh->source : "";
}

const Physics::Impl::Triangles& Physics::Impl::triangles(const std::string& source) {
    const auto [entry, added] = meshes.try_emplace(source);
    Triangles& result = entry->second;
    if (!added) return result;
    const auto append = [&](const Geometry& geometry) {
        const uint32_t first = static_cast<uint32_t>(result.corners.size());
        for (const Vertex& vertex : geometry.vertices) result.corners.push_back(vertex.position);
        for (const uint32_t index : geometry.indices) result.indices.push_back(first + index);
    };
    if (is_builtin_mesh(source)) {
        append(make_builtin_mesh(source));
        return result;
    }
    const Result<Model> model = load_project_model(root, source, false);
    if (!model.ok()) {
        messages.push_back("a collider has no shape: " + model.error().message);
        return result;
    }
    for (const Model::Part& part : model.value().parts) append(*part.geometry);
    if (const Terrain* terrain = model.value().terrain.get()) {
        // Only for a hull, which does not need every point.
        const uint32_t step = std::max(terrain->points / 128, 1u);
        for (uint32_t z = 0; z < terrain->points; z += step) {
            for (uint32_t x = 0; x < terrain->points; x += step) {
                result.corners.push_back(terrain->position(x, z));
            }
        }
    }
    return result;
}

JPH::ShapeRefC Physics::Impl::make_shape(const Collider& collider, const std::string& mesh,
                                         glm::vec3 scale) {
    if (mesh.empty()) return make_simple_shape(collider, scale);
    JPH::ShapeRefC& shape = shapes[{mesh, collider.shape, scale.x, scale.y, scale.z}];
    if (shape != nullptr) return shape;
    JPH::ShapeSettings::ShapeResult made;
    if (mesh.ends_with(kTerrainSuffix) && collider.shape == ColliderShape::kMesh) {
        const Result<Terrain> terrain = load_terrain(root, root / mesh);
        if (terrain.ok()) {
            made = make_terrain_shape(terrain.value(), scale);
        } else {
            made.SetError(terrain.error().message.c_str());
        }
    } else if (const Triangles& source = triangles(mesh); collider.shape == ColliderShape::kHull) {
        JPH::Array<JPH::Vec3> points;
        for (const glm::vec3 corner : source.corners) points.push_back(to_jolt(corner * scale));
        made = JPH::ConvexHullShapeSettings(points, 0.02f).Create();
    } else {
        JPH::VertexList corners;
        for (const glm::vec3 corner : source.corners) {
            const glm::vec3 scaled = corner * scale;
            corners.push_back(JPH::Float3(scaled.x, scaled.y, scaled.z));
        }
        JPH::IndexedTriangleList faces;
        for (size_t i = 0; i + 2 < source.indices.size(); i += 3) {
            faces.push_back(JPH::IndexedTriangle(source.indices[i], source.indices[i + 1],
                                                 source.indices[i + 2], 0));
        }
        made = JPH::MeshShapeSettings(std::move(corners), std::move(faces)).Create();
    }
    if (made.HasError()) {
        messages.push_back("the collider of \"" + mesh +
                           "\" is now a small ball: " + std::string(made.GetError().c_str()));
        shape = new JPH::SphereShape(0.05f);
    } else {
        shape = made.Get();
    }
    return shape;
}

// One shape with the collider at every place of a .copies.json file.
JPH::ShapeRefC Physics::Impl::repeat_shape(const Collider& collider, const std::string& mesh,
                                           glm::vec3 scale, const std::string& copies) {
    Errors errors;
    JPH::StaticCompoundShapeSettings all;
    for (const Copy& copy : load_copies(root / copies, errors)) {
        all.AddShape(to_jolt(copy.position * scale),
                     JPH::Quat::sRotation(JPH::Vec3::sAxisY(), glm::radians(copy.turn)),
                     make_shape(collider, mesh, scale * copy.size));
    }
    for (const Error& error : errors) messages.push_back(error.message);
    const JPH::ShapeSettings::ShapeResult made = all.Create();
    if (made.IsValid()) return made.Get();
    messages.push_back("the copies in \"" + copies +
                       "\" have no collider: " + std::string(made.GetError().c_str()));
    return new JPH::SphereShape(0.05f);
}

// Makes the vehicle of a body again if any of its parts have changed, and passes on the controls.
void Physics::Impl::sync_vehicle(Entity entity, BodyRecord& record) {
    const Vehicle* vehicle = world.get<Vehicle>(entity);
    std::vector<std::pair<Entity, Wheel>> wheels;
    if (vehicle != nullptr && record.body.type == BodyType::kDynamic) {
        for (const Entity wheel : world.with<Wheel>()) {
            if (world.parent(wheel) == entity) wheels.emplace_back(wheel, *world.get<Wheel>(wheel));
        }
        std::sort(wheels.begin(), wheels.end(),
                  [](const auto& a, const auto& b) { return pack(a.first) < pack(b.first); });
    }
    if (wheels.empty()) {
        remove_vehicle(record);
        record.wheels.clear();
        return;
    }
    if (record.vehicle == nullptr || record.setup != vehicle->setup || record.wheels != wheels) {
        std::vector<glm::vec3> rests;
        for (const auto& [wheel, settings] : wheels) {
            const Transform* transform = world.get<Transform>(wheel);
            const glm::vec3 position = transform != nullptr ? transform->position : glm::vec3(0.0f);
            const auto rest = record.rests.try_emplace(pack(wheel), position * record.pose.scale);
            rests.push_back(rest.first->second);
        }
        remove_vehicle(record);
        record.setup = vehicle->setup;
        record.wheels = wheels;

        JPH::VehicleConstraintSettings settings;
        settings.mUp = JPH::Vec3::sAxisY();
        settings.mForward = -JPH::Vec3::sAxisZ();
        const auto controller = JPH::Ref(new JPH::WheeledVehicleControllerSettings());
        controller->mEngine.mMaxTorque = record.setup.engine_torque;
        controller->mEngine.mMaxRPM = record.setup.max_rpm;
        controller->mTransmission.mShiftUpRPM = 0.8f * record.setup.max_rpm;
        controller->mTransmission.mShiftDownRPM = 0.4f * record.setup.max_rpm;
        controller->mTransmission.mSwitchTime = record.setup.shift_seconds;
        controller->mTransmission.mClutchReleaseTime = record.setup.shift_seconds;
        // Wheels at the same place along the car form an axle.
        std::vector<std::pair<size_t, size_t>> axles;
        for (size_t i = 0; i < wheels.size(); ++i) {
            const Wheel& wheel = wheels[i].second;
            const auto made = JPH::Ref(new JPH::WheelSettingsWV());
            made->mSuspensionMinLength = 0.05f;
            made->mSuspensionMaxLength = 0.05f + wheel.travel;
            made->mPosition =
                to_jolt(rests[i]) + JPH::Vec3(0.0f, 0.05f + 0.5f * wheel.travel, 0.0f);
            made->mWheelForward = settings.mForward;
            made->mSuspensionSpring.mFrequency = wheel.stiffness;
            made->mSuspensionSpring.mDamping = wheel.damping;
            made->mRadius = wheel.radius;
            made->mWidth = wheel.width;
            constexpr float kTireDensity = 200.0f;
            const float mass = kTireDensity * 3.14f * wheel.radius * wheel.radius * wheel.width;
            made->mInertia = std::max(0.5f * mass * wheel.radius * wheel.radius, 0.05f);
            made->mMaxSteerAngle = glm::radians(wheel.max_steer);
            made->mMaxBrakeTorque = wheel.brake_torque;
            made->mMaxHandBrakeTorque = wheel.handbrake_torque;
            for (JPH::LinearCurve* curve :
                 {&made->mLongitudinalFriction, &made->mLateralFriction}) {
                for (JPH::LinearCurve::Point& point : curve->mPoints) point.mY *= wheel.grip;
            }
            settings.mWheels.push_back(made.GetPtr());
            for (size_t j = 0; j < i; ++j) {
                if (std::abs(rests[i].z - rests[j].z) < 0.1f) axles.emplace_back(j, i);
            }
        }
        float engine_share = 0.0f;
        for (auto [left, right] : axles) {
            if (rests[left].x > rests[right].x) std::swap(left, right);
            JPH::VehicleAntiRollBar bar;
            bar.mLeftWheel = static_cast<int>(left);
            bar.mRightWheel = static_cast<int>(right);
            bar.mStiffness = record.setup.anti_roll;
            settings.mAntiRollBars.push_back(bar);
            if (!wheels[left].second.driven && !wheels[right].second.driven) continue;
            JPH::VehicleDifferentialSettings differential;
            differential.mLeftWheel = static_cast<int>(left);
            differential.mRightWheel = static_cast<int>(right);
            differential.mDifferentialRatio = record.setup.gear_ratio;
            controller->mDifferentials.push_back(differential);
            engine_share += 1.0f;
        }
        for (JPH::VehicleDifferentialSettings& differential : controller->mDifferentials) {
            differential.mEngineTorqueRatio = 1.0f / engine_share;
        }
        settings.mController = controller;
        // No lock is needed, because only one thread uses the bodies.
        JPH::Body* body = system.GetBodyLockInterfaceNoLock().TryGetBody(record.id);
        record.vehicle = new JPH::VehicleConstraint(*body, settings);
        record.vehicle->SetVehicleCollisionTester(
            new JPH::VehicleCollisionTesterCastCylinder(kLooseLayer));
        system.AddConstraint(record.vehicle);
        system.AddStepListener(record.vehicle);
    }

    auto* controller = static_cast<JPH::WheeledVehicleController*>(record.vehicle->GetController());
    float forward = vehicle->throttle;
    float brake = vehicle->brake;
    const glm::quat rotation = to_glm(bodies().GetRotation(record.id));
    const float speed =
        glm::dot(to_glm(bodies().GetLinearVelocity(record.id)), rotation * glm::vec3(0, 0, -1));
    // Pressing the other way brakes until the car nearly stands still.
    if (forward * speed < 0.0f && std::abs(speed) > 1.0f) {
        brake = std::max(brake, std::abs(forward));
        forward = 0.0f;
    }
    controller->SetDriverInput(forward, vehicle->steer, brake, vehicle->handbrake);
    if (forward != 0.0f || vehicle->steer != 0.0f) bodies().ActivateBody(record.id);
}

void Physics::Impl::write_wheels(BodyRecord& record) {
    if (record.vehicle == nullptr) return;
    for (size_t i = 0; i < record.wheels.size(); ++i) {
        const Entity entity = record.wheels[i].first;
        if (!world.alive(entity)) continue;
        const JPH::Mat44 place = record.vehicle->GetWheelLocalTransform(
            static_cast<JPH::uint>(i), JPH::Vec3::sAxisX(), JPH::Vec3::sAxisY());
        Transform& transform = world.add<Transform>(entity);
        transform.position = to_glm(place.GetTranslation()) / record.pose.scale;
        transform.rotation = to_degrees(to_glm(place.GetRotation().GetQuaternion()));
    }
}

void Physics::Impl::find_parts() {
    parts.clear();
    for (const Entity entity : world.with<Collider>()) {
        const Collider& collider = *world.get<Collider>(entity);
        if (!collider.part) continue;
        const Entity body = body_of(world, entity);
        if (!world.alive(body)) continue;
        Part part{collider, mesh_of(entity, collider)};
        for (Entity at = entity; at != body; at = world.parent(at)) {
            if (const Transform* transform = world.get<Transform>(at)) {
                part.place = transform->matrix() * part.place;
            }
        }
        parts[pack(body)].push_back(std::move(part));
    }
}

void Physics::Impl::sync_bodies(float dt) {
    find_parts();
    for (auto it = records.begin(); it != records.end();) {
        const Entity entity = unpack(it->first);
        if (is_body(entity)) {
            ++it;
            continue;
        }
        remove(it->second);
        it = records.erase(it);
    }
    for (const Entity entity : world.with<Collider>()) {
        if (is_body(entity)) sync_body(entity, dt);
    }
    for (const auto& [key, found] : parts) {
        const Entity entity = unpack(key);
        if (world.get<Collider>(entity) == nullptr && is_body(entity)) sync_body(entity, dt);
    }
    sync_joints();
    sync_added();
}

JPH::Ref<JPH::TwoBodyConstraint> Physics::Impl::make_joint(const Joint& joint, const Pose& rest,
                                                           glm::vec3 scale, glm::vec3 other_scale,
                                                           JPH::Body& other, JPH::Body& body) {
    // Jolt measures from the centers of mass.
    const JPH::Vec3 center = body.GetShape()->GetCenterOfMass();
    const JPH::Vec3 other_center = other.GetShape()->GetCenterOfMass();
    const glm::vec3 anchor = joint.anchor * scale;
    const JPH::Vec3 point = to_jolt(anchor) - center;
    const JPH::Vec3 other_point = to_jolt(rest.position + rest.rotation * anchor) - other_center;
    const JPH::Quat turn = to_jolt(rest.rotation);
    const JPH::Vec3 axis = to_jolt(joint.axis).NormalizedOr(JPH::Vec3::sAxisY());
    const JPH::Vec3 normal = axis.GetNormalizedPerpendicular();
    const bool limited = joint.min < joint.max;
    const auto setup = [&](auto& settings) {
        settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
        settings.mPoint1 = other_point;
        settings.mPoint2 = point;
    };
    if (joint.type == JointType::kHinge) {
        JPH::HingeConstraintSettings settings;
        setup(settings);
        settings.mHingeAxis1 = turn * axis;
        settings.mHingeAxis2 = axis;
        settings.mNormalAxis1 = turn * normal;
        settings.mNormalAxis2 = normal;
        if (limited) {
            settings.mLimitsMin = glm::radians(std::max(joint.min - joint.start, -180.0f));
            settings.mLimitsMax = glm::radians(std::min(joint.max - joint.start, 180.0f));
        }
        settings.mMaxFrictionTorque = joint.friction;
        settings.mMotorSettings.SetTorqueLimit(joint.strength);
        return static_cast<JPH::TwoBodyConstraint*>(settings.Create(other, body));
    }
    if (joint.type == JointType::kSlide) {
        JPH::SliderConstraintSettings settings;
        setup(settings);
        settings.mSliderAxis1 = turn * axis;
        settings.mSliderAxis2 = axis;
        settings.mNormalAxis1 = turn * normal;
        settings.mNormalAxis2 = normal;
        if (limited) {
            settings.mLimitsMin = joint.min - joint.start;
            settings.mLimitsMax = joint.max - joint.start;
        }
        settings.mMaxFrictionForce = joint.friction;
        settings.mMotorSettings.SetForceLimit(joint.strength);
        return static_cast<JPH::TwoBodyConstraint*>(settings.Create(other, body));
    }
    if (joint.type == JointType::kFixed) {
        JPH::FixedConstraintSettings settings;
        setup(settings);
        settings.mAxisX1 = turn * axis;
        settings.mAxisX2 = axis;
        settings.mAxisY1 = turn * normal;
        settings.mAxisY2 = normal;
        return static_cast<JPH::TwoBodyConstraint*>(settings.Create(other, body));
    }
    if (joint.type == JointType::kRope) {
        JPH::DistanceConstraintSettings settings;
        setup(settings);
        settings.mPoint1 = to_jolt(joint.to_anchor * other_scale) - other_center;
        settings.mMinDistance = 0.0f;
        settings.mMaxDistance = joint.length;
        return static_cast<JPH::TwoBodyConstraint*>(settings.Create(other, body));
    }
    JPH::PointConstraintSettings settings;
    setup(settings);
    return static_cast<JPH::TwoBodyConstraint*>(settings.Create(other, body));
}

void Physics::Impl::sync_joints() {
    for (auto it = joints.begin(); it != joints.end();) {
        if (world.get<Joint>(unpack(it->first)) != nullptr) {
            ++it;
            continue;
        }
        release(it->first, it->second);
        it = joints.erase(it);
    }
    for (const Entity entity : world.with<Joint>()) sync_joint(entity, *world.get<Joint>(entity));

    // Jolt solves each step in a few rounds, which is enough for one motor. Motors in a row, as
    // in a robot arm, pass their work on from link to link, and shake each other with too few.
    // The most rounds of all joints between bodies that touch or hold each other count.
    constexpr JPH::uint kRoundsPerMotor = 10;
    constexpr JPH::uint kMostMotors = 12;
    for (const auto& [key, record] : joints) {
        if (record.constraint == nullptr) continue;
        JPH::uint motors = 0;
        JPH::uint links = 0;
        for (auto at = joints.find(key); at != joints.end() && at->second.constraint != nullptr;
             at = joints.find(at->second.other_key)) {
            if (at->second.made.motor != MotorType::kNone) ++motors;
            // Bodies may hold each other in a circle.
            if (motors == kMostMotors || ++links == 64) break;
        }
        record.constraint->SetNumVelocityStepsOverride(motors > 1 ? motors * kRoundsPerMotor : 0);
    }
}

// Makes a joint again if it or one of its bodies has changed, and passes on what its motor does.
void Physics::Impl::sync_joint(Entity entity, const Joint& joint) {
    const uint64_t key = pack(entity);
    const auto body = records.find(key);
    if (body == records.end() || body->second.body.type != BodyType::kDynamic) return;
    const Entity partner = joint_partner(world, entity, joint);
    const auto other = world.alive(partner) ? records.find(pack(partner)) : records.end();
    const uint64_t other_key = other != records.end() ? other->first : 0;
    // Nobody to hold on to yet, or not any more.
    const bool lost = !joint.to.empty() && other == records.end();

    const auto [entry, added] = joints.try_emplace(key);
    JointRecord& record = entry->second;
    // The target of a motor changes often, and needs no new joint.
    Joint settings = joint;
    settings.target = record.made.target;
    const bool same_place = !added && record.made.type == joint.type &&
                            record.made.to == joint.to && record.other_key == other_key;
    if (record.constraint != nullptr && !lost && same_place && settings == record.made) {
        if (joint.target != record.made.target) bodies().ActivateBody(body->second.id);
    } else {
        release(key, record);
        if (lost) return;
        if (!same_place) {
            const Pose above = other != records.end() ? other->second.pose : Pose();
            const glm::quat back = glm::inverse(above.rotation);
            record.rest.position = back * (body->second.pose.position - above.position);
            record.rest.rotation = back * body->second.pose.rotation;
        }
        const JPH::BodyLockInterfaceNoLock& lock = system.GetBodyLockInterfaceNoLock();
        JPH::Body& other_body =
            other != records.end() ? *lock.TryGetBody(other->second.id) : JPH::Body::sFixedToWorld;
        record.body = body->second.id;
        record.other = other != records.end() ? other->second.id : JPH::BodyID();
        record.other_key = other_key;
        record.constraint =
            make_joint(joint, record.rest, body->second.pose.scale,
                       other != records.end() ? other->second.pose.scale : glm::vec3(1.0f),
                       other_body, *lock.TryGetBody(record.body));
        system.AddConstraint(record.constraint);
        if (!joint.collide) recorder.join(key, other_key);
        bodies().ActivateBody(record.body);
    }
    record.made = joint;

    const JPH::EMotorState state =
        joint.motor == MotorType::kNone ? JPH::EMotorState::Off : JPH::EMotorState::Velocity;
    // Jolt's own motors for positions are springs, which give way under a load. This slows down
    // near the target instead, and then holds with all its strength. Jolt also counts from where
    // the bodies are at the start.
    const auto speed_from = [&](float position) {
        if (joint.motor != MotorType::kPosition) return joint.target;
        constexpr float kShareLeftPerSecond = 10.0f;
        const float limit = joint.speed > 0.0f ? joint.speed : INFINITY;
        return std::clamp((joint.target - joint.start - position) * kShareLeftPerSecond, -limit,
                          limit);
    };
    if (joint.type == JointType::kHinge) {
        auto* hinge = static_cast<JPH::HingeConstraint*>(record.constraint.GetPtr());
        hinge->SetMotorState(state);
        hinge->SetTargetAngularVelocity(
            glm::radians(speed_from(glm::degrees(hinge->GetCurrentAngle()))));
    } else if (joint.type == JointType::kSlide) {
        auto* slide = static_cast<JPH::SliderConstraint*>(record.constraint.GetPtr());
        slide->SetMotorState(state);
        slide->SetTargetVelocity(speed_from(slide->GetCurrentPosition()));
    }
}

JPH::ShapeRefC Physics::Impl::join_shapes(JPH::ShapeRefC own, const std::vector<Part>& body_parts,
                                          glm::vec3 scale) {
    JPH::StaticCompoundShapeSettings all;
    if (own != nullptr) all.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), own);
    for (const Part& part : body_parts) {
        const Pose place = decompose(glm::scale(glm::mat4(1.0f), scale) * part.place);
        all.AddShape(to_jolt(place.position), to_jolt(place.rotation),
                     make_shape(part.collider, part.mesh, place.scale));
    }
    const JPH::ShapeSettings::ShapeResult made = all.Create();
    if (made.IsValid()) return made.Get();
    messages.push_back("cannot join these colliders: " + std::string(made.GetError().c_str()));
    return new JPH::SphereShape(0.05f);
}

void Physics::Impl::sync_body(Entity entity, float dt) {
    static const std::vector<Part> kNoParts;
    const auto with_parts = parts.find(pack(entity));
    const std::vector<Part>& body_parts = with_parts == parts.end() ? kNoParts : with_parts->second;
    const Collider* own = world.get<Collider>(entity);
    const Collider& collider = own != nullptr ? *own : body_parts.front().collider;
    const RigidBody* component = world.get<RigidBody>(entity);
    RigidBody body;
    body.type = BodyType::kStatic;
    if (component != nullptr) body = *component;
    const Pose pose = decompose(world.world_matrix(entity));
    const uint64_t key = pack(entity);
    auto found = records.find(key);

    glm::vec3 velocity(0.0f);
    glm::vec3 turning(0.0f);
    std::map<uint64_t, glm::vec3> rests;
    if (found != records.end() &&
        (found->second.collider != collider || found->second.parts != body_parts ||
         found->second.body != body || !same_scale(found->second.pose.scale, pose.scale))) {
        velocity = to_glm(bodies().GetLinearVelocity(found->second.id));
        turning = to_glm(bodies().GetAngularVelocity(found->second.id));
        rests = std::move(found->second.rests);
        remove(found->second);
        records.erase(found);
        found = records.end();
    }
    if (found == records.end()) {
        JPH::EMotionType motion = body.type == BodyType::kDynamic     ? JPH::EMotionType::Dynamic
                                  : body.type == BodyType::kKinematic ? JPH::EMotionType::Kinematic
                                                                      : JPH::EMotionType::Static;
        JPH::ShapeRefC shape;
        if (own != nullptr) shape = make_shape(collider, mesh_of(entity, collider), pose.scale);
        if (const Mesh* mesh = world.get<Mesh>(entity); mesh != nullptr && !mesh->copies.empty()) {
            shape = repeat_shape(collider, mesh_of(entity, collider), pose.scale, mesh->copies);
            motion = JPH::EMotionType::Static;
        }
        if (!body_parts.empty()) shape = join_shapes(shape, body_parts, pose.scale);
        if (body.center_of_mass != glm::vec3(0.0f)) {
            shape = new JPH::OffsetCenterOfMassShape(shape, to_jolt(body.center_of_mass));
        }
        const bool has_mesh =
            collider.shape == ColliderShape::kMesh ||
            std::any_of(body_parts.begin(), body_parts.end(), [](const Part& part) {
                return part.collider.shape == ColliderShape::kMesh;
            });
        if (has_mesh && motion != JPH::EMotionType::Static) {
            messages.push_back("\"" + world.name(entity) +
                               "\" has a mesh collider, so it cannot move (use a hull)");
            motion = JPH::EMotionType::Static;
        }
        JPH::BodyCreationSettings settings(shape, to_jolt(pose.position), to_jolt(pose.rotation),
                                           motion,
                                           motion == JPH::EMotionType::Static      ? kStillLayer
                                           : motion == JPH::EMotionType::Kinematic ? kDrivenLayer
                                                                                   : kLooseLayer);
        settings.mUserData = key;
        settings.mIsSensor = collider.sensor;
        settings.mFriction = collider.friction;
        settings.mRestitution = collider.bounce;
        settings.mGravityFactor = body.gravity;
        settings.mLinearDamping = body.damping;
        settings.mAngularDamping = body.angular_damping;
        // Thin walls must stop fast things.
        if (motion == JPH::EMotionType::Dynamic) {
            settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
        }
        if (motion != JPH::EMotionType::Static)
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = body.mass;
        if (body.lock_rotation) {
            settings.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX |
                                    JPH::EAllowedDOFs::TranslationY |
                                    JPH::EAllowedDOFs::TranslationZ;
        }
        if (motion != JPH::EMotionType::Static) {
            settings.mLinearVelocity = to_jolt(velocity);
            settings.mAngularVelocity = to_jolt(turning);
        }
        const JPH::BodyID id = bodies().CreateAndAddBody(settings, JPH::EActivation::Activate);
        if (id.IsInvalid()) return;  // The body limit is reached.
        const Transform* transform = world.get<Transform>(entity);
        BodyRecord& record = records[key];
        record.id = id;
        record.collider = collider;
        record.parts = body_parts;
        record.body = body;
        record.pose = pose;
        if (transform != nullptr) record.written = *transform;
        record.rests = std::move(rests);
        sync_vehicle(entity, record);
        return;
    }
    BodyRecord& record = found->second;
    if (body.type == BodyType::kKinematic) {
        bodies().MoveKinematic(record.id, to_jolt(pose.position), to_jolt(pose.rotation), dt);
    } else if (body.type == BodyType::kStatic) {
        if (pose != record.pose) {
            bodies().SetPositionAndRotation(record.id, to_jolt(pose.position),
                                            to_jolt(pose.rotation), JPH::EActivation::DontActivate);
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
    sync_vehicle(entity, record);
}

void Physics::Impl::write_transforms() {
    // Parents first, because places are written relative to them.
    std::vector<std::pair<int, uint64_t>> order;
    for (const auto& [key, record] : records) {
        if (record.body.type != BodyType::kDynamic) continue;
        int depth = 0;
        for (Entity above = world.parent(unpack(key)); world.alive(above);
             above = world.parent(above)) {
            ++depth;
        }
        order.emplace_back(depth, key);
    }
    std::sort(order.begin(), order.end());
    for (const auto& [depth, key] : order) write_transform(unpack(key), records.at(key));
}

void Physics::Impl::write_transform(Entity entity, BodyRecord& record) {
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
    transform.rotation = to_degrees(local_rotation);
    record.written = transform;
    write_wheels(record);
}

Physics::Impl::BodyRecord* Physics::Impl::record_of(Entity entity) {
    auto found = records.find(pack(entity));
    const RigidBody* wanted = world.get<RigidBody>(entity);
    const bool changed =
        found != records.end() && wanted != nullptr && wanted->type != found->second.body.type;
    if (changed || (found == records.end() && has_body(world, entity))) {
        // A script has just created it or let go of it, and wants to give it a speed.
        find_parts();
        if (is_body(entity)) sync_body(entity, 1.0f);
        found = records.find(pack(entity));
    }
    return found != records.end() ? &found->second : nullptr;
}

Physics::Impl::BodyRecord* Physics::Impl::moving(Entity entity) {
    BodyRecord* record = record_of(entity);
    return record != nullptr && record->body.type != BodyType::kStatic ? record : nullptr;
}

// Water pushes bodies up by the weight of what they displace.
void Physics::Impl::float_bodies(float dt) {
    if (waters.update(world).empty()) return;
    const JPH::BodyLockInterface& locks = system.GetBodyLockInterfaceNoLock();
    for (auto& [key, record] : records) {
        if (record.body.type != BodyType::kDynamic || record.body.buoyancy <= 0.0f) continue;
        if (world.get<RigidBody>(unpack(key)) == nullptr) continue;
        const JPH::Body* body = locks.TryGetBody(record.id);
        const JPH::AABox box = body->GetWorldSpaceBounds();
        const glm::vec3 middle = to_glm(body->GetCenterOfMassPosition());
        const std::optional<WaterPoint> surface = waters.at(world, middle);
        if (!surface || box.mMin.GetY() > surface->height + 1.0f) continue;
        // The plane that fits the surface around it best, so that a ship does not feel every small
        // wave.
        const float x = 0.6f * box.GetExtent().GetX();
        const float z = 0.6f * box.GetExtent().GetZ();
        const auto height = [&](float right, float back) {
            const auto point = waters.at(world, middle + glm::vec3(right, 0.0f, back));
            return point ? point->height : surface->height;
        };
        const float right = height(x, 0.0f);
        const float left = height(-x, 0.0f);
        const float back = height(0.0f, z);
        const float front = height(0.0f, -z);
        const float average = 0.2f * (surface->height + right + left + back + front);
        const glm::vec3 normal = glm::normalize(
            glm::vec3((left - right) / (2.0f * x), 1.0f, (front - back) / (2.0f * z)));
        constexpr float kWaterDensity = 1000.0f;
        // Something as light as a balloon would shoot up so fast that it leaves the water again in
        // the next tick.
        const float carried = std::min(
            record.body.buoyancy * kWaterDensity * body->GetShape()->GetVolume() / record.body.mass,
            8.0f);
        constexpr float kLinearDrag = 0.8f;
        constexpr float kAngularDrag = 0.2f;
        bodies().ApplyBuoyancyImpulse(record.id, to_jolt(glm::vec3(middle.x, average, middle.z)),
                                      to_jolt(normal), carried, kLinearDrag, kAngularDrag,
                                      JPH::Vec3::sZero(), record.body.gravity * system.GetGravity(),
                                      dt);
    }
}

Physics::Physics(World& world, std::filesystem::path root) {
    initialize_jolt();
    impl_ = std::make_unique<Impl>(world, std::move(root));
    prepare();
}

void Physics::prepare() {
    impl_->sync_bodies(1.0f);
}

Physics::~Physics() {
    while (!impl_->added_bodies.empty()) impl_->remove_added(impl_->added_bodies.begin()->first);
    for (auto& [key, joint] : impl_->joints) impl_->release(key, joint);
    for (auto& [key, record] : impl_->records) impl_->remove(record);
}

std::vector<Contact> Physics::step(float dt) {
    impl_->sync_bodies(dt);
    impl_->float_bodies(dt);
    impl_->recorder.records.clear();
    impl_->recorder.touches.clear();
    impl_->contacts_sorted = false;
    impl_->system.Update(dt, 1, &impl_->temporary, &impl_->jobs);
    impl_->write_transforms();

    // Bodies can touch in several places. The hardest hit counts.
    auto& records = impl_->recorder.records;
    std::stable_sort(records.begin(), records.end(), [](const auto& a, const auto& b) {
        return std::tuple(a.a, a.b, -a.speed) < std::tuple(b.a, b.b, -b.speed);
    });
    std::vector<Contact> contacts;
    for (size_t i = 0; i < records.size(); ++i) {
        const auto& record = records[i];
        if (i > 0 && records[i - 1].a == record.a && records[i - 1].b == record.b) continue;
        contacts.push_back({unpack(record.a), unpack(record.b), record.point, record.speed});
    }
    return contacts;
}

std::vector<std::string> Physics::take_messages() {
    return std::exchange(impl_->messages, {});
}

std::optional<RayHit> Physics::raycast(glm::vec3 origin, glm::vec3 direction, float max_distance,
                                       Entity ignored) {
    const float length = glm::length(direction);
    if (length < 1e-6f || max_distance <= 0.0f) return std::nullopt;
    const glm::vec3 reach = direction / length * max_distance;
    const JPH::RRayCast ray(to_jolt(origin), to_jolt(reach));
    // Also skips what extensions have added to that entity.
    class Filter final : public JPH::BodyFilter {
    public:
        Filter(const ContactRecorder& owners, Entity skipped)
            : owners_(owners), skipped_(skipped) {}
        bool ShouldCollideLocked(const JPH::Body& body) const override {
            return owners_.entity_of(body.GetUserData()) != skipped_;
        }

    private:
        const ContactRecorder& owners_;
        Entity skipped_;
    };
    const Filter filter(impl_->recorder, ignored);
    JPH::RayCastResult hit;
    if (!impl_->system.GetNarrowPhaseQueryNoLock().CastRay(ray, hit, {}, {}, filter)) {
        return std::nullopt;
    }
    const JPH::RVec3 point = ray.GetPointOnRay(hit.mFraction);
    const JPH::Body* body = impl_->system.GetBodyLockInterfaceNoLock().TryGetBody(hit.mBodyID);
    return RayHit{impl_->recorder.entity_of(body->GetUserData()), origin + reach * hit.mFraction,
                  to_glm(body->GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point)),
                  max_distance * hit.mFraction};
}

namespace {

class SoundFilter final : public JPH::BodyFilter {
public:
    SoundFilter(const ContactRecorder& owners, const std::vector<Entity>& ignored)
        : owners_(owners), ignored_(ignored) {}
    bool ShouldCollideLocked(const JPH::Body& body) const override {
        if (body.IsSensor()) return false;
        const Entity entity = owners_.entity_of(body.GetUserData());
        return std::find(ignored_.begin(), ignored_.end(), entity) == ignored_.end();
    }

private:
    const ContactRecorder& owners_;
    const std::vector<Entity>& ignored_;
};

}  // namespace

std::optional<Walls::Hit> Physics::hit(glm::vec3 from, glm::vec3 direction, float distance,
                                       const std::vector<Entity>& ignored) {
    const JPH::RRayCast ray(to_jolt(from), to_jolt(direction * distance));
    // A ray that starts inside of something comes out of it, instead of being stuck there.
    JPH::RayCastSettings settings;
    settings.mTreatConvexAsSolid = false;
    settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> found;
    impl_->system.GetNarrowPhaseQueryNoLock().CastRay(ray, settings, found, {}, {},
                                                      SoundFilter(impl_->recorder, ignored));
    if (!found.HadHit()) return std::nullopt;
    const JPH::RVec3 point = ray.GetPointOnRay(found.mHit.mFraction);
    const JPH::Body* body =
        impl_->system.GetBodyLockInterfaceNoLock().TryGetBody(found.mHit.mBodyID);
    const glm::vec3 normal =
        to_glm(body->GetWorldSpaceSurfaceNormal(found.mHit.mSubShapeID2, point));
    return Hit{from + direction * (distance * found.mHit.mFraction),
               glm::dot(normal, direction) > 0.0f ? -normal : normal,
               distance * found.mHit.mFraction};
}

int Physics::count(glm::vec3 from, glm::vec3 to, const std::vector<Entity>& ignored) {
    const JPH::RRayCast ray(to_jolt(from), to_jolt(to - from));
    // Only where the ray goes into something, not where it comes out.
    JPH::RayCastSettings settings;
    settings.mTreatConvexAsSolid = false;
    settings.mBackFaceModeTriangles = JPH::EBackFaceMode::IgnoreBackFaces;
    JPH::AllHitCollisionCollector<JPH::CastRayCollector> found;
    impl_->system.GetNarrowPhaseQueryNoLock().CastRay(ray, settings, found, {}, {},
                                                      SoundFilter(impl_->recorder, ignored));
    return static_cast<int>(found.mHits.size());
}

std::optional<WaterPoint> Physics::water(glm::vec3 point) {
    return impl_->waters.at(impl_->world, point);
}

std::vector<Entity> Physics::overlap(glm::vec3 center, float radius) {
    if (radius <= 0.0f) return {};
    const JPH::SphereShape sphere(radius);
    sphere.SetEmbedded();
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> found;
    impl_->system.GetNarrowPhaseQueryNoLock().CollideShape(
        &sphere, JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sTranslation(to_jolt(center)),
        JPH::CollideShapeSettings(), JPH::RVec3::sZero(), found);
    std::vector<uint64_t> keys;
    for (const JPH::CollideShapeResult& hit : found.mHits) {
        keys.push_back(pack(impl_->recorder.entity_of(impl_->bodies().GetUserData(hit.mBodyID2))));
    }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    std::vector<Entity> entities;
    for (const uint64_t key : keys) entities.push_back(unpack(key));
    return entities;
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

glm::vec3 Physics::angular_velocity(Entity entity) {
    const Impl::BodyRecord* record = impl_->moving(entity);
    return record != nullptr ? to_glm(impl_->bodies().GetAngularVelocity(record->id))
                             : glm::vec3(0.0f);
}

void Physics::set_angular_velocity(Entity entity, glm::vec3 velocity) {
    if (const Impl::BodyRecord* record = impl_->moving(entity)) {
        impl_->bodies().SetAngularVelocity(record->id, to_jolt(velocity));
    }
}

void Physics::push(Entity entity, glm::vec3 impulse, std::optional<glm::vec3> point) {
    const Impl::BodyRecord* record = impl_->moving(entity);
    if (record == nullptr) return;
    if (point) {
        impl_->bodies().AddImpulse(record->id, to_jolt(impulse), to_jolt(*point));
    } else {
        impl_->bodies().AddImpulse(record->id, to_jolt(impulse));
    }
}

void Physics::spin(Entity entity, glm::vec3 impulse) {
    if (const Impl::BodyRecord* record = impl_->moving(entity)) {
        impl_->bodies().AddAngularImpulse(record->id, to_jolt(impulse));
    }
}

std::optional<VehicleState> Physics::vehicle(Entity entity) {
    const Impl::BodyRecord* record = impl_->moving(entity);
    if (record == nullptr || record->vehicle == nullptr) return std::nullopt;
    const auto* controller =
        static_cast<const JPH::WheeledVehicleController*>(record->vehicle->GetController());
    VehicleState state;
    const glm::quat rotation = to_glm(impl_->bodies().GetRotation(record->id));
    state.speed = glm::dot(velocity(entity), rotation * glm::vec3(0, 0, -1));
    state.rpm = controller->GetEngine().GetCurrentRPM();
    state.gear = controller->GetTransmission().GetCurrentGear();
    for (size_t i = 0; i < record->wheels.size(); ++i) {
        const JPH::Wheel& wheel = *record->vehicle->GetWheel(static_cast<JPH::uint>(i));
        VehicleState::WheelState wheel_state;
        wheel_state.entity = record->wheels[i].first;
        if (wheel.HasContact()) {
            wheel_state.ground =
                impl_->recorder.entity_of(impl_->bodies().GetUserData(wheel.GetContactBodyID()));
            const JPH::Vec3 body_velocity =
                impl_->bodies().GetPointVelocity(record->id, wheel.GetContactPosition());
            const JPH::Vec3 over = body_velocity - wheel.GetContactPointVelocity();
            const float rolling = wheel.GetAngularVelocity() * wheel.GetSettings()->mRadius;
            const float along = over.Dot(wheel.GetContactLongitudinal()) - rolling;
            const float across = over.Dot(wheel.GetContactLateral());
            wheel_state.slip = std::sqrt(along * along + across * across);
        }
        state.wheels.push_back(wheel_state);
    }
    return state;
}

std::optional<JointState> Physics::joint(Entity entity) {
    const auto found = impl_->joints.find(pack(entity));
    if (found == impl_->joints.end() || found->second.constraint == nullptr) return std::nullopt;
    const Impl::JointRecord& joint = found->second;
    const JPH::BodyLockInterfaceNoLock& lock = impl_->system.GetBodyLockInterfaceNoLock();
    const JPH::Body& body = *lock.TryGetBody(joint.body);
    const JPH::Body& other =
        joint.other.IsInvalid() ? JPH::Body::sFixedToWorld : *lock.TryGetBody(joint.other);
    const JPH::Vec3 axis =
        body.GetRotation() * to_jolt(joint.made.axis).NormalizedOr(JPH::Vec3::sAxisY());
    JointState state;
    if (joint.made.type == JointType::kHinge) {
        const auto* hinge = static_cast<const JPH::HingeConstraint*>(joint.constraint.GetPtr());
        state.position = joint.made.start + glm::degrees(hinge->GetCurrentAngle());
        const JPH::Vec3 turning = body.GetAngularVelocity() - other.GetAngularVelocity();
        state.speed = glm::degrees(turning.Dot(axis));
    } else if (joint.made.type == JointType::kSlide) {
        const auto* slide = static_cast<const JPH::SliderConstraint*>(joint.constraint.GetPtr());
        state.position = joint.made.start + slide->GetCurrentPosition();
        const JPH::RVec3 point = body.GetCenterOfMassPosition();
        state.speed = (body.GetLinearVelocity() - other.GetPointVelocity(point)).Dot(axis);
    }
    return state;
}

Bodies& Physics::for_extensions() {
    return *impl_;
}

}  // namespace kiln
