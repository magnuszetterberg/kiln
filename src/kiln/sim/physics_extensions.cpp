// The part of physics that extensions use. It has the bodies and joints that they add.

#include "kiln/sim/physics.h"

// Jolt.h must come before every other Jolt header.
#include <Jolt/Jolt.h>

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyPair.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/StateRecorder.h>

#include <algorithm>
#include <cstring>
#include <glm/gtc/type_ptr.hpp>
#include <numbers>

#include "kiln/sim/physics_impl.h"

namespace kiln {

using namespace jolt;

namespace {

// What fits into a body of Jolt.
constexpr uint32_t kMostRounds = 255;

glm::quat quat_of(const float (&q)[4]) {
    return glm::normalize(glm::quat(q[3], q[0], q[1], q[2]));
}
JPH::Vec3 jolt_vector(const float (&v)[3]) {
    return {v[0], v[1], v[2]};
}
void store(glm::vec3 from, float (&to)[3]) {
    std::copy_n(glm::value_ptr(from), 3, to);
}

// The entity of an added body does not change, so its key can be its number. Entities begin at 0,
// which means nothing here.
uint64_t number_of(uint64_t key) {
    return key < kAdded ? key + 1 : key;
}

uint32_t kind_of(const JPH::Body& body) {
    return body.IsSensor() ? uint32_t{KILN_SENSOR} : kind_in(body.GetObjectLayer());
}

Result<JPH::ShapeRefC> shape_of(const kiln_solid& solid) {
    if (solid.shape == KILN_HULL) {
        JPH::Array<JPH::Vec3> points;
        for (uint32_t i = 0; i < solid.point_count; ++i) {
            const float* point = solid.points + size_t{i} * 3;
            points.push_back(JPH::Vec3(point[0], point[1], point[2]));
        }
        const JPH::ShapeSettings::ShapeResult made =
            JPH::ConvexHullShapeSettings(points, 0.02f).Create();
        if (made.IsValid()) return JPH::ShapeRefC(made.Get());
        return Error{"these points make no hull: " + std::string(made.GetError().c_str()),
                     "use at least 4 points that are not all in one plane"};
    }
    Collider collider;
    collider.shape = solid.shape == KILN_BALL      ? ColliderShape::kSphere
                     : solid.shape == KILN_CAPSULE ? ColliderShape::kCapsule
                                                   : ColliderShape::kBox;
    collider.size = glm::make_vec3(solid.size);
    collider.radius = solid.radius;
    collider.height = solid.height;
    return make_simple_shape(collider, glm::vec3(1.0f));
}

void apply(const kiln_drive& drive, JPH::SixDOFConstraint& constraint) {
    using Axis = JPH::SixDOFConstraint::EAxis;
    constexpr float kPi = std::numbers::pi_v<float>;
    JPH::Vec3 low = JPH::Vec3::sZero();
    JPH::Vec3 high = JPH::Vec3::sZero();
    for (uint32_t i = 0; i < 3; ++i) {
        const Axis axis = static_cast<Axis>(Axis::RotationX + static_cast<int>(i));
        const bool turns = drive.low[i] < drive.high[i];
        if (turns) {
            low.SetComponent(i, std::clamp(drive.low[i], -kPi, kPi));
            high.SetComponent(i, std::clamp(drive.high[i], -kPi, kPi));
        }
        const bool drives = turns && drive.strength[i] > 0.0f;
        constraint.GetMotorSettings(axis).SetTorqueLimit(std::max(drive.strength[i], 0.0f));
        constraint.SetMotorState(axis, drives ? JPH::EMotorState::Velocity : JPH::EMotorState::Off);
    }
    constraint.SetRotationLimits(low, high);
    constraint.SetTargetAngularVelocityCS(jolt_vector(drive.speed));
}

class Found final : public JPH::BodyFilter {
public:
    Found(const World& world, const ContactRecorder& owners, const kiln_filter* filter)
        : world_(world), owners_(owners), filter_(filter) {}

    bool ShouldCollideLocked(const JPH::Body& body) const override {
        const uint32_t kinds = filter_ != nullptr ? filter_->kinds : kAllKinds;
        if ((kinds & kind_of(body)) == 0) return false;
        if (filter_ != nullptr && body.IsDynamic() &&
            (body.GetMotionProperties()->GetInverseMass() * filter_->lightest > 1.0f ||
             (filter_->fastest > 0.0f &&
              body.GetLinearVelocity().LengthSq() > filter_->fastest * filter_->fastest))) {
            return false;
        }
        const Entity entity = owners_.entity_of(body.GetUserData());
        if (!world_.alive(entity)) return false;
        for (uint32_t i = 0; filter_ != nullptr && i < filter_->ignored_count; ++i) {
            const kiln_entity ignored = filter_->ignored[i];
            if (Entity{ignored.index, ignored.generation} == entity) return false;
        }
        return true;
    }

private:
    const World& world_;
    const ContactRecorder& owners_;
    const kiln_filter* filter_;
};

// The first thing that stops a movement. What it only leaves or slides along does not.
class Obstacle final : public JPH::CastShapeCollector {
public:
    explicit Obstacle(JPH::Vec3Arg motion) : motion_(motion) {}

    void AddHit(const JPH::ShapeCastResult& hit) override {
        const JPH::Vec3 into = hit.mPenetrationAxis.NormalizedOr(motion_.Normalized());
        if (motion_.Dot(into) <= 1e-4f * motion_.Length()) return;
        if (hit.GetEarlyOutFraction() >= GetEarlyOutFraction()) return;
        UpdateEarlyOutFraction(hit.GetEarlyOutFraction());
        nearest = hit;
        normal = -into;
        found = true;
    }

    JPH::ShapeCastResult nearest;
    JPH::Vec3 normal = JPH::Vec3::sZero();
    bool found = false;

private:
    JPH::Vec3 motion_;
};

// Jolt only tells the impulses of its contacts in what it saves to repeat a simulation.
class Recording final : public JPH::StateRecorder {
public:
    void WriteBytes(const void* data, size_t size) override {
        const size_t end = bytes_.size();
        bytes_.resize(end + size);
        std::memcpy(bytes_.data() + end, data, size);
    }
    void ReadBytes(void* data, size_t size) override {
        failed_ = failed_ || size > bytes_.size() - next_;
        if (failed_) {
            std::memset(data, 0, size);
            return;
        }
        std::memcpy(data, bytes_.data() + next_, size);
        next_ += size;
    }
    bool IsEOF() const override { return next_ == bytes_.size(); }
    bool IsFailed() const override { return failed_; }

    template <typename T>
    T next() {
        T value{};
        Read(value);
        return value;
    }
    template <typename... T>
    void skip() {
        ((void)next<T>(), ...);
    }

private:
    std::vector<uint8_t> bytes_;
    size_t next_ = 0;
    bool failed_ = false;
};

struct ContactImpulse {
    float push = 0.0f;
    float first_friction = 0.0f;
    float second_friction = 0.0f;
};

// In the format of ContactConstraintManager::ManifoldCache::SaveState.
std::map<JPH::SubShapeIDPair, ContactImpulse> contact_impulses(const JPH::PhysicsSystem& system) {
    Recording recording;
    system.SaveState(recording, JPH::EStateRecorderState::Contacts);
    std::map<JPH::SubShapeIDPair, ContactImpulse> impulses;
    recording.skip<JPH::EStateRecorderState>();
    const uint32_t pairs = recording.next<uint32_t>();
    for (uint32_t pair = 0; pair < pairs && !recording.IsFailed(); ++pair) {
        // Where one body is in the other, and how it is turned.
        recording.skip<JPH::BodyPair, JPH::Float3, JPH::Float3>();
        const uint32_t places = recording.next<uint32_t>();
        for (uint32_t place = 0; place < places && !recording.IsFailed(); ++place) {
            ContactImpulse& impulse = impulses[recording.next<JPH::SubShapeIDPair>()];
            const uint16_t points = recording.next<uint16_t>();
            recording.skip<JPH::Float3>();  // the normal
            impulse.first_friction = recording.next<float>();
            impulse.second_friction = recording.next<float>();
            recording.skip<float>();  // the friction against turning around the normal
            for (uint16_t point = 0; point < points; ++point) {
                recording.skip<JPH::Float3, JPH::Float3>();  // the point in both bodies
                impulse.push += recording.next<float>();
            }
        }
    }
    return impulses;
}

}  // namespace

std::pair<uint64_t, JPH::Body*> Physics::Impl::find_body(uint64_t number) {
    const JPH::BodyLockInterface& locks = system.GetBodyLockInterfaceNoLock();
    if (number >= kAdded) {
        const auto found = added_bodies.find(number);
        if (found == added_bodies.end() || !world.alive(recorder.entity_of(number))) return {};
        return {number, locks.TryGetBody(found->second.id)};
    }
    if (number == 0) return {};
    const uint64_t key = number - 1;
    const BodyRecord* record = world.alive(unpack(key)) ? record_of(unpack(key)) : nullptr;
    if (record == nullptr) return {};
    return {key, locks.TryGetBody(record->id)};
}

uint64_t Physics::Impl::body(Entity entity) {
    if (!world.alive(entity) || record_of(entity) == nullptr) return 0;
    return number_of(pack(entity));
}

Result<uint64_t> Physics::Impl::add_body(const kiln_body& body) {
    const Entity entity{body.entity.index, body.entity.generation};
    if (!world.alive(entity)) return uint64_t{0};
    const Result<JPH::ShapeRefC> made = shape_of(body.solid);
    if (!made.ok()) return made.error();
    JPH::ShapeRefC shape = made.value();
    if (body.center != nullptr) {
        const JPH::Vec3 center(body.center[0], body.center[1], body.center[2]);
        shape = new JPH::OffsetCenterOfMassShape(shape, center - shape->GetCenterOfMass());
    }
    const bool loose = body.mass > 0.0f;
    const kiln_handling& handling = body.handling;
    JPH::BodyCreationSettings settings(
        shape, JPH::RVec3(jolt_vector(body.motion.position)),
        to_jolt(quat_of(body.motion.rotation)),
        loose ? JPH::EMotionType::Dynamic : JPH::EMotionType::Kinematic,
        layer_of(loose ? KILN_LOOSE : KILN_DRIVEN, handling.touches));
    const uint64_t key = kAdded | ++last_number;
    settings.mUserData = key;
    settings.mFriction = handling.friction;
    settings.mRestitution = handling.bounce;
    settings.mGravityFactor = handling.gravity;
    settings.mLinearDamping = handling.damping;
    settings.mAngularDamping = handling.spin_damping;
    settings.mAllowSleeping = handling.never_sleeps == 0;
    settings.mNumVelocityStepsOverride = std::min(handling.speed_rounds, kMostRounds);
    settings.mNumPositionStepsOverride = std::min(handling.place_rounds, kMostRounds);
    settings.mLinearVelocity = jolt_vector(body.motion.velocity);
    settings.mAngularVelocity = jolt_vector(body.motion.spin);
    // Thin walls must stop fast things.
    if (loose) settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
    settings.mMassPropertiesOverride.mMass = loose ? body.mass : 1.0f;
    settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    if (loose && body.inertia != nullptr) {
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
        settings.mMassPropertiesOverride.mInertia =
            JPH::Mat44::sScale(JPH::Vec3(body.inertia[0], body.inertia[1], body.inertia[2]));
    }
    const JPH::Body* created = bodies().CreateBody(settings);
    if (created == nullptr) return uint64_t{0};  // The body limit is reached.
    recorder.owners[key] = {entity, (handling.touches & KILN_OWN) != 0};
    added_bodies[key] = {created->GetID(), handling};
    if (handling.absent == 0) bodies().AddBody(created->GetID(), JPH::EActivation::Activate);
    return key;
}

void Physics::Impl::remove_added(uint64_t key) {
    const auto found = added_bodies.find(key);
    const JPH::BodyID id = found->second.id;
    release_added_joints(id);
    std::erase_if(added_joints, [&](const auto& joint) {
        return joint.second.made.a == key || joint.second.made.b == key;
    });
    std::erase_if(recorder.ignored,
                  [&](const auto& pair) { return pair.first == key || pair.second == key; });
    leave(id);
    bodies().DestroyBody(id);
    recorder.owners.erase(key);
    added_bodies.erase(found);
}

// Takes a body out of the world. What was lying on it falls.
void Physics::Impl::leave(JPH::BodyID id) {
    const JPH::Body* body = system.GetBodyLockInterfaceNoLock().TryGetBody(id);
    if (!body->IsInBroadPhase()) return;
    JPH::AABox around = body->GetWorldSpaceBounds();
    around.ExpandBy(JPH::Vec3::sReplicate(0.05f));
    bodies().ActivateBodiesInAABox(around, {}, {});
    bodies().RemoveBody(id);
}

bool Physics::Impl::remove_body(uint64_t body) {
    if (!added_bodies.contains(body)) return false;
    remove_added(body);
    return true;
}

bool Physics::Impl::handle(uint64_t number, const kiln_handling& handling) {
    const auto found = added_bodies.find(number);
    if (found == added_bodies.end()) return false;
    JPH::Body* body = find_body(number).second;
    if (body == nullptr) return false;
    if (std::memcmp(&found->second.handling, &handling, sizeof(handling)) == 0) return true;
    const JPH::BodyID id = body->GetID();
    const kiln_handling before = std::exchange(found->second.handling, handling);
    const bool was_absent = before.absent != 0;
    const bool other_rounds = before.speed_rounds != handling.speed_rounds ||
                              before.place_rounds != handling.place_rounds;
    const kiln_kind kind = body->IsDynamic() ? KILN_LOOSE : KILN_DRIVEN;
    recorder.owners[number].touches_own = (handling.touches & KILN_OWN) != 0;
    body->SetFriction(handling.friction);
    body->SetRestitution(handling.bounce);
    body->SetAllowSleeping(handling.never_sleeps == 0);
    JPH::MotionProperties& motion = *body->GetMotionProperties();
    motion.SetGravityFactor(handling.gravity);
    motion.SetLinearDamping(handling.damping);
    motion.SetAngularDamping(handling.spin_damping);
    motion.SetNumVelocityStepsOverride(std::min(handling.speed_rounds, kMostRounds));
    motion.SetNumPositionStepsOverride(std::min(handling.place_rounds, kMostRounds));
    bodies().SetObjectLayer(id, layer_of(kind, handling.touches));
    if (handling.absent != 0) {
        leave(id);
    } else if (was_absent) {
        bodies().AddBody(id, JPH::EActivation::Activate);
    } else {
        // Whether it touches other bodies of its entity is not checked again while nothing moves.
        bodies().InvalidateContactCache(id);
        bodies().ActivateBody(id);
    }
    if ((handling.absent != 0) != was_absent || other_rounds) {
        for (auto& [key, joint] : added_joints) {
            if (joint.made.a == number || joint.made.b == number) enable(joint);
        }
    }
    return true;
}

bool Physics::Impl::facts(uint64_t number, kiln_body_facts& facts) {
    const auto [key, body] = find_body(number);
    if (body == nullptr) return false;
    const Entity entity = recorder.entity_of(key);
    facts.entity = {entity.index, entity.generation};
    facts.kind = static_cast<int32_t>(kind_of(*body));
    facts.mass = body->IsDynamic() ? 1.0f / body->GetMotionProperties()->GetInverseMass() : 0.0f;
    store(to_glm(JPH::Vec3(body->GetCenterOfMassPosition())), facts.center);
    return true;
}

bool Physics::Impl::read(uint64_t number, kiln_motion& motion) {
    const JPH::Body* body = find_body(number).second;
    if (body == nullptr) return false;
    store(to_glm(JPH::Vec3(body->GetPosition())), motion.position);
    const JPH::Quat rotation = body->GetRotation();
    for (int i = 0; i < 4; ++i) motion.rotation[i] = rotation.GetXYZW()[static_cast<uint32_t>(i)];
    store(to_glm(body->GetLinearVelocity()), motion.velocity);
    store(to_glm(body->GetAngularVelocity()), motion.spin);
    return true;
}

bool Physics::Impl::write(uint64_t number, const kiln_motion& motion) {
    const auto [key, body] = find_body(number);
    if (body == nullptr || body->IsStatic()) return false;
    const JPH::BodyID id = body->GetID();
    bodies().SetPositionRotationAndVelocity(id, JPH::RVec3(jolt_vector(motion.position)),
                                            to_jolt(quat_of(motion.rotation)),
                                            jolt_vector(motion.velocity), jolt_vector(motion.spin));
    if (body->IsInBroadPhase()) bodies().ActivateBody(id);
    // The body of an entity follows its transform.
    if (key < kAdded) write_transform(unpack(key), records.at(key));
    return true;
}

bool Physics::Impl::push(uint64_t number, const kiln_push& push) {
    const JPH::Body* body = find_body(number).second;
    if (body == nullptr) return false;
    if (!body->IsDynamic() || !body->IsInBroadPhase()) return true;
    bodies().AddImpulse(body->GetID(), jolt_vector(push.impulse));
    bodies().AddAngularImpulse(body->GetID(), jolt_vector(push.spin));
    return true;
}

Result<uint64_t> Physics::Impl::add_joint(const kiln_joint& joint) {
    const JPH::Body* a = find_body(joint.a).second;
    const JPH::Body* b = find_body(joint.b).second;
    if (b == nullptr || (a == nullptr && joint.a != 0)) return uint64_t{0};
    if (a == b || (!b->IsDynamic() && (a == nullptr || !a->IsDynamic()))) {
        return Error{"a joint has nothing to move",
                     "give it two different bodies, and at least one that is KILN_LOOSE"};
    }
    const uint64_t number = ++last_number;
    connect(added_joints[number] = {joint});
    return number;
}

bool Physics::Impl::connect(AddedJoint& joint) {
    const auto [a_key, a] = find_body(joint.made.a);
    const auto [b_key, b] = find_body(joint.made.b);
    if (b == nullptr || (a == nullptr && joint.made.a != 0)) return false;
    JPH::Body& other = a != nullptr ? *a : JPH::Body::sFixedToWorld;
    // Jolt measures from the centers of mass.
    const auto center = [](const JPH::Body& body) { return body.GetShape()->GetCenterOfMass(); };
    const JPH::Quat a_turn = to_jolt(quat_of(joint.made.a_rotation));
    const JPH::Quat b_turn = to_jolt(quat_of(joint.made.b_rotation));
    JPH::SixDOFConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
    settings.mPosition1 = JPH::RVec3(jolt_vector(joint.made.a_position) - center(other));
    settings.mPosition2 = JPH::RVec3(jolt_vector(joint.made.b_position) - center(*b));
    settings.mAxisX1 = a_turn.RotateAxisX();
    settings.mAxisY1 = a_turn.RotateAxisY();
    settings.mAxisX2 = b_turn.RotateAxisX();
    settings.mAxisY2 = b_turn.RotateAxisY();
    settings.mSwingType = JPH::ESwingType::Pyramid;
    using Axis = JPH::SixDOFConstraintSettings::EAxis;
    for (const Axis axis : {Axis::TranslationX, Axis::TranslationY, Axis::TranslationZ}) {
        settings.MakeFixedAxis(axis);
    }
    joint.constraint = static_cast<JPH::SixDOFConstraint*>(settings.Create(other, *b));
    apply(joint.made.drive, *joint.constraint);
    system.AddConstraint(joint.constraint);
    if (a != nullptr && joint.made.touch == 0) recorder.join(a_key, b_key);
    enable(joint);
    return true;
}

// A joint lets go while one of its bodies is not in the world.
void Physics::Impl::enable(AddedJoint& joint) {
    if (joint.constraint == nullptr) return;
    JPH::Body* const ends[] = {joint.constraint->GetBody1(), joint.constraint->GetBody2()};
    const auto there = [](const JPH::Body* body) {
        return body == &JPH::Body::sFixedToWorld || body->IsInBroadPhase();
    };
    joint.constraint->SetEnabled(there(ends[0]) && there(ends[1]));
    // Bodies only bring their rounds to contacts. A joint needs those of its bodies too.
    JPH::uint speed_rounds = 0;
    JPH::uint place_rounds = 0;
    for (const JPH::Body* body : ends) {
        if (!body->IsDynamic()) continue;
        const JPH::MotionProperties& motion = *body->GetMotionProperties();
        speed_rounds = std::max(speed_rounds, motion.GetNumVelocityStepsOverride());
        place_rounds = std::max(place_rounds, motion.GetNumPositionStepsOverride());
    }
    joint.constraint->SetNumVelocityStepsOverride(speed_rounds);
    joint.constraint->SetNumPositionStepsOverride(place_rounds);
    // It must not begin with what it did before.
    joint.constraint->ResetWarmStart();
    wake(joint);
}

void Physics::Impl::wake(const AddedJoint& joint) {
    for (const JPH::Body* body : {joint.constraint->GetBody1(), joint.constraint->GetBody2()}) {
        if (body->IsStatic() || body->IsActive() || !body->IsInBroadPhase()) continue;
        bodies().ActivateBody(body->GetID());
    }
}

void Physics::Impl::release(AddedJoint& joint) {
    if (joint.constraint == nullptr) return;
    wake(joint);
    system.RemoveConstraint(joint.constraint);
    if (joint.made.a != 0 && joint.made.touch == 0) {
        recorder.part(joint.constraint->GetBody1()->GetUserData(),
                      joint.constraint->GetBody2()->GetUserData());
    }
    joint.constraint = nullptr;
}

void Physics::Impl::release_added_joints(JPH::BodyID body) {
    for (auto& [number, joint] : added_joints) {
        if (joint.constraint == nullptr) continue;
        if (joint.constraint->GetBody1()->GetID() == body ||
            joint.constraint->GetBody2()->GetID() == body) {
            release(joint);
        }
    }
}

bool Physics::Impl::remove_joint(uint64_t number) {
    const auto found = added_joints.find(number);
    if (found == added_joints.end()) return false;
    release(found->second);
    added_joints.erase(found);
    return true;
}

bool Physics::Impl::drive(uint64_t number, const kiln_drive& drive) {
    const auto found = added_joints.find(number);
    if (found == added_joints.end()) return false;
    AddedJoint& joint = found->second;
    if (std::memcmp(&joint.made.drive, &drive, sizeof(drive)) == 0) return true;
    joint.made.drive = drive;
    if (joint.constraint == nullptr) return true;
    apply(drive, *joint.constraint);
    wake(joint);
    return true;
}

void Physics::Impl::sync_added() {
    std::vector<uint64_t> gone;
    for (const auto& [key, body] : added_bodies) {
        if (!world.alive(recorder.entity_of(key))) gone.push_back(key);
    }
    for (const uint64_t key : gone) remove_added(key);
    std::erase_if(added_joints, [&](auto& joint) {
        return joint.second.constraint == nullptr && !connect(joint.second);
    });
}

bool Physics::Impl::ignore(uint64_t a, uint64_t b, bool ignored) {
    const auto [a_key, a_body] = find_body(a);
    const auto [b_key, b_body] = find_body(b);
    if (a_body == nullptr || b_body == nullptr) return false;
    const std::pair<uint64_t, uint64_t> pair = std::minmax(a_key, b_key);
    const bool changed =
        ignored ? recorder.ignored.insert(pair).second : recorder.ignored.erase(pair) > 0;
    if (!changed) return true;
    // Whether they may touch is not checked again while nothing moves.
    for (const JPH::Body* body : {a_body, b_body}) {
        if (body->IsStatic() || !body->IsInBroadPhase()) continue;
        bodies().InvalidateContactCache(body->GetID());
        bodies().ActivateBody(body->GetID());
    }
    return true;
}

const std::vector<kiln_contact>& Physics::Impl::contacts(uint64_t body) {
    static const std::vector<kiln_contact> kNone;
    if (!std::exchange(contacts_sorted, true)) sort_contacts();
    const auto found = contact_lists.find(body);
    return found != contact_lists.end() ? found->second : kNone;
}

// Makes one contact of all places where two bodies touch, for each of the two.
void Physics::Impl::sort_contacts() {
    contact_lists.clear();
    if (recorder.touches.empty()) return;
    std::map<JPH::SubShapeIDPair, ContactImpulse> impulses = contact_impulses(system);
    struct Sum {
        glm::vec3 point{0.0f};
        glm::vec3 normal{0.0f};
        glm::vec3 impulse{0.0f};
        glm::vec3 a_velocity{0.0f};
        glm::vec3 b_velocity{0.0f};
        float weight = 0.0f;
    };
    std::map<std::pair<uint64_t, uint64_t>, Sum> sums;
    for (const ContactRecorder::Touch& touch : recorder.touches) {
        glm::vec3 impulse = touch.impulse;
        if (const auto known = impulses.extract(touch.place); !known.empty()) {
            const ContactImpulse& real = known.mapped();
            const JPH::Vec3 normal = to_jolt(touch.normal);
            const JPH::Vec3 first = normal.GetNormalizedPerpendicular();
            const JPH::Vec3 second = normal.Cross(first);
            impulse = to_glm(real.push * normal + real.first_friction * first +
                             real.second_friction * second);
        }
        // Jolt also reports what is only close.
        const float weight = glm::length(impulse);
        if (weight < 1e-6f) continue;
        Sum& sum = sums[{touch.a, touch.b}];
        sum.point += weight * touch.point;
        sum.normal += weight * touch.normal;
        sum.impulse += impulse;
        sum.a_velocity += weight * touch.a_velocity;
        sum.b_velocity += weight * touch.b_velocity;
        sum.weight += weight;
    }
    const auto add = [&](uint64_t key, uint64_t other, const Sum& sum, float side,
                         glm::vec3 velocity) {
        const Entity entity = recorder.entity_of(other);
        kiln_contact contact{};
        contact.body = number_of(other);
        contact.entity = {entity.index, entity.generation};
        store(sum.point / sum.weight, contact.point);
        const float length = glm::length(sum.normal);
        if (length > 0.0f) store(side * sum.normal / length, contact.normal);
        store(side * sum.impulse, contact.impulse);
        store(velocity / sum.weight, contact.velocity);
        contact_lists[number_of(key)].push_back(contact);
    };
    for (const auto& [pair, sum] : sums) {
        add(pair.second, pair.first, sum, 1.0f, sum.a_velocity);
        add(pair.first, pair.second, sum, -1.0f, sum.b_velocity);
    }
    const auto strength = [](const kiln_contact& contact) {
        return glm::length(glm::make_vec3(contact.impulse));
    };
    for (auto& [body, list] : contact_lists) {
        std::stable_sort(list.begin(), list.end(),
                         [&](const auto& a, const auto& b) { return strength(a) > strength(b); });
    }
}

bool Physics::Impl::ray(glm::vec3 from, glm::vec3 to, const kiln_filter* filter, kiln_hit& hit) {
    const JPH::RRayCast ray(to_jolt(from), to_jolt(to - from));
    if (ray.mDirection.IsNearZero()) return false;
    const Found wanted(world, recorder, filter);
    JPH::RayCastResult result;
    if (!system.GetNarrowPhaseQueryNoLock().CastRay(ray, result, {}, {}, wanted)) return false;
    const JPH::Body* body = system.GetBodyLockInterfaceNoLock().TryGetBody(result.mBodyID);
    const JPH::RVec3 point = ray.GetPointOnRay(result.mFraction);
    describe(*body, hit);
    store(to_glm(JPH::Vec3(point)), hit.point);
    store(to_glm(body->GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point)), hit.normal);
    hit.distance = result.mFraction * glm::length(to - from);
    return true;
}

void Physics::Impl::describe(const JPH::Body& body, kiln_hit& hit) const {
    const Entity entity = recorder.entity_of(body.GetUserData());
    hit.body = number_of(body.GetUserData());
    hit.entity = {entity.index, entity.generation};
}

Result<bool> Physics::Impl::sweep(const kiln_solid& solid, glm::vec3 position, glm::quat rotation,
                                  glm::vec3 motion, const kiln_filter* filter, kiln_hit& hit) {
    const Result<JPH::ShapeRefC> shape = shape_of(solid);
    if (!shape.ok()) return shape.error();
    if (to_jolt(motion).IsNearZero()) return false;
    const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(
        shape.value(), JPH::Vec3::sReplicate(1.0f),
        JPH::RMat44::sRotationTranslation(to_jolt(rotation), JPH::RVec3(to_jolt(position))),
        to_jolt(motion));
    JPH::ShapeCastSettings settings;
    settings.mReturnDeepestPoint = true;
    const Found wanted(world, recorder, filter);
    Obstacle obstacle(to_jolt(motion));
    system.GetNarrowPhaseQueryNoLock().CastShape(cast, settings, JPH::RVec3::sZero(), obstacle, {},
                                                 {}, wanted);
    if (!obstacle.found) return false;
    const JPH::BodyLockInterface& locks = system.GetBodyLockInterfaceNoLock();
    describe(*locks.TryGetBody(obstacle.nearest.mBodyID2), hit);
    store(to_glm(obstacle.nearest.mContactPointOn2), hit.point);
    store(to_glm(obstacle.normal), hit.normal);
    hit.distance = obstacle.nearest.mFraction * glm::length(motion);
    return true;
}

kiln_walked Physics::Impl::walk(const kiln_walk& walk, float dt, const kiln_filter* filter) {
    // Jolt keeps this much space around the shape, which counts as part of it here.
    constexpr float kPadding = 0.02f;
    // The number is only for contacts between several of them.
    JPH::CharacterVirtualSettings settings;
    settings.mID = JPH::CharacterID(1);
    const float radius = walk.radius - kPadding;
    const float half_line = 0.5f * walk.height - walk.radius;
    JPH::Ref<JPH::Shape> shape;
    if (half_line > 1e-3f) {
        shape = new JPH::CapsuleShape(half_line, radius);
    } else {
        shape = new JPH::SphereShape(radius);
    }
    settings.mShape = shape;
    // Jolt lifts the shape by its padding.
    settings.mShapeOffset = JPH::Vec3(0, 0.5f * walk.height - kPadding, 0);
    settings.mCharacterPadding = kPadding;
    settings.mMaxSlopeAngle = walk.steepest;
    settings.mMaxStrength = 0.0f;
    const JPH::RVec3 start(jolt_vector(walk.position));
    JPH::Ref<JPH::CharacterVirtual> character =
        new JPH::CharacterVirtual(&settings, start, JPH::Quat::sIdentity(), &system);
    const Found wanted(world, recorder, filter);
    character->RefreshContacts({}, {}, wanted, {}, temporary);
    const JPH::Vec3 velocity = jolt_vector(walk.velocity);
    const bool jumps = velocity.GetY() > 1e-3f;
    const bool stood =
        !jumps && character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
    // The ground may move.
    const JPH::Vec3 carried = stood ? character->GetGroundVelocity() : JPH::Vec3::sZero();
    JPH::Vec3 wanted_velocity = velocity;
    if (stood) {
        // Along a slope, so that it is as fast on the map as on level ground. Beside a wall, Jolt
        // can give the direction of that instead, which is no slope to follow.
        const JPH::Vec3 up = character->GetGroundNormal();
        const bool is_slope = up.GetY() >= std::cos(walk.steepest);
        wanted_velocity.SetY(
            is_slope ? -(up.GetX() * velocity.GetX() + up.GetZ() * velocity.GetZ()) / up.GetY()
                     : 0.0f);
    }
    character->SetLinearVelocity(wanted_velocity + carried);
    JPH::CharacterVirtual::ExtendedUpdateSettings steps;
    const JPH::Vec3 step(0, jumps ? 0.0f : walk.step, 0);
    steps.mStickToFloorStepDown = -step;
    steps.mWalkStairsStepUp = step;
    if (dt > 0.0f) {
        character->ExtendedUpdate(dt, JPH::Vec3::sZero(), steps, {}, {}, wanted, {}, temporary);
    }
    kiln_walked walked{};
    const JPH::Vec3 moved(character->GetPosition() - start);
    store(to_glm(JPH::Vec3(character->GetPosition())), walked.position);
    JPH::Vec3 left = dt > 0.0f ? moved / dt - carried : velocity;
    const bool on_floor = character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
    walked.on_floor = on_floor && !jumps ? 1 : 0;
    // Walls only take speed away. Being pushed out of something that it was inside of gives none.
    const JPH::Vec3 asked(velocity.GetX(), 0, velocity.GetZ());
    const float climbed = left.GetY();
    left.SetY(0.0f);
    if (left.Dot(asked) <= 0.0f) {
        left = JPH::Vec3::sZero();
    } else if (left.LengthSq() > asked.LengthSq()) {
        left *= asked.Length() / left.Length();
    }
    // Being lifted by a step or lowered by a slope is no speed of its own.
    const float rise = velocity.GetY();
    left.SetY(walked.on_floor != 0 ? 0.0f : rise > 0.0f ? std::clamp(climbed, 0.0f, rise) : rise);
    store(to_glm(left), walked.velocity);
    if (walked.on_floor != 0) {
        const JPH::Body* floor =
            system.GetBodyLockInterfaceNoLock().TryGetBody(character->GetGroundBodyID());
        if (floor != nullptr) walked.floor = number_of(floor->GetUserData());
    }
    return walked;
}

Result<std::vector<kiln_hit>> Physics::Impl::overlap(const kiln_solid& solid, glm::vec3 position,
                                                     glm::quat rotation,
                                                     const kiln_filter* filter) {
    const Result<JPH::ShapeRefC> made = shape_of(solid);
    if (!made.ok()) return made.error();
    const JPH::ShapeRefC& shape = made.value();
    const JPH::RMat44 place =
        JPH::RMat44::sRotationTranslation(to_jolt(rotation), JPH::RVec3(to_jolt(position)))
            .PreTranslated(shape->GetCenterOfMass());
    const Found wanted(world, recorder, filter);
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> found;
    system.GetNarrowPhaseQueryNoLock().CollideShape(shape, JPH::Vec3::sReplicate(1.0f), place,
                                                    JPH::CollideShapeSettings(),
                                                    JPH::RVec3::sZero(), found, {}, {}, wanted);
    // One for each body, where it is deepest.
    std::map<uint64_t, kiln_hit> deepest;
    const JPH::BodyLockInterface& locks = system.GetBodyLockInterfaceNoLock();
    for (const JPH::CollideShapeResult& result : found.mHits) {
        const JPH::Body& body = *locks.TryGetBody(result.mBodyID2);
        const auto [entry, added] = deepest.try_emplace(body.GetUserData());
        kiln_hit& hit = entry->second;
        if (!added && hit.distance >= result.mPenetrationDepth) continue;
        describe(body, hit);
        store(to_glm(result.mContactPointOn2), hit.point);
        store(to_glm(-result.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY())), hit.normal);
        hit.distance = result.mPenetrationDepth;
    }
    std::vector<kiln_hit> hits;
    for (const auto& [key, hit] : deepest) hits.push_back(hit);
    std::stable_sort(hits.begin(), hits.end(),
                     [](const kiln_hit& a, const kiln_hit& b) { return a.distance > b.distance; });
    return hits;
}

}  // namespace kiln
