#include <cmath>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <numbers>

#include "extension_game.h"

namespace {

const kiln_physics* physics = nullptr;
// What the extension of the current test does in every tick, and where.
std::function<void(kiln_context*)> act;

// A game whose extension calls act at a place in the tick.
template <int32_t kPlace>
void acting(kiln_setup* setup, kiln_get get) {
    begin(setup, get);
    physics = static_cast<const kiln_physics*>(get(setup, KILN_PHYSICS));
    REQUIRE(physics != nullptr);
    core->add_step(setup, kPlace, [](void*, kiln_context* context) {
        if (act) act(context);
    });
}

struct PhysicsGame : Game {
    explicit PhysicsGame(const std::string& entities,
                         kiln::Extensions::Main main = acting<KILN_AFTER_ANIMATION>,
                         const std::string& script = "")
        : Game({main}) {
        act = nullptr;
        write("a.lua", script);
        write("a.scene.json", "{\"entities\": {" + entities + "}}");
        simulation->restart(open(), "a.scene.json");
    }
    ~PhysicsGame() { act = nullptr; }

    // Runs one tick in which the extension does this.
    void once(std::function<void(kiln_context*)> what) {
        act = std::move(what);
        run(1);
        act = nullptr;
    }
};

kiln_entity named(kiln_context* context, const char* name) {
    kiln_entity entity{};
    REQUIRE(core->find(context, name, &entity) == 1);
    return entity;
}

const char* const kGround = R"("ground": {"transform": {"position": [0, -0.5, 0]},
    "collider": {"size": [50, 1, 50]}}, "owner": {"transform": {}, "script": {"source": "a.lua"}})";

kiln_handling usual() {
    kiln_handling handling{};
    handling.touches = KILN_STILL | KILN_DRIVEN | KILN_LOOSE;
    handling.gravity = 1.0f;
    handling.friction = 0.5f;
    return handling;
}
kiln_body box(kiln_entity entity, glm::vec3 position, float mass, float size = 1.0f) {
    kiln_body body{};
    body.entity = entity;
    body.solid.shape = KILN_BOX;
    for (float& side : body.solid.size) side = size;
    body.mass = mass;
    std::copy_n(glm::value_ptr(position), 3, body.motion.position);
    body.motion.rotation[3] = 1.0f;
    body.handling = usual();
    return body;
}
kiln_joint joint(uint64_t a, glm::vec3 a_position, uint64_t b, glm::vec3 b_position) {
    kiln_joint made{};
    made.a = a;
    made.b = b;
    std::copy_n(glm::value_ptr(a_position), 3, made.a_position);
    std::copy_n(glm::value_ptr(b_position), 3, made.b_position);
    made.a_rotation[3] = 1.0f;
    made.b_rotation[3] = 1.0f;
    return made;
}

kiln_motion motion_of(kiln_context* context, uint64_t body) {
    kiln_motion motion{};
    CHECK(physics->read(context, &body, &motion, 1) == 1);
    return motion;
}
// How far a body is turned around X, Y, and Z, for turns around one of them.
glm::vec3 turn_of(const kiln_motion& motion) {
    const glm::quat q(motion.rotation[3], motion.rotation[0], motion.rotation[1],
                      motion.rotation[2]);
    return 2.0f * glm::vec3(std::atan2(q.x, q.w), std::atan2(q.y, q.w), std::atan2(q.z, q.w));
}
std::vector<kiln_contact> contacts_of(kiln_context* context, uint64_t body) {
    const kiln_contact* contacts = nullptr;
    uint32_t count = 0;
    physics->contacts(context, body, &contacts, &count);
    return {contacts, contacts + count};
}

}  // namespace

TEST_CASE("an extension moves and pushes the bodies of entities") {
    PhysicsGame game(std::string(kGround) + R"(,
        "crate": {"transform": {"position": [0, 5, 0]}, "collider": {},
                  "rigid_body": {"mass": 4, "damping": 0, "gravity": 0}},
        "lift": {"transform": {"position": [9, 0, 0]}, "collider": {},
                 "rigid_body": {"type": "kinematic"}},
        "alarm": {"transform": {"position": [-9, 0, 0]}, "collider": {"sensor": true}},
        "sign": {"transform": {}})");
    uint64_t crate = 0;
    game.once([&](kiln_context* context) {
        crate = physics->body(context, named(context, "crate"));
        CHECK(crate != 0);
        CHECK(physics->body(context, named(context, "crate")) == crate);
        CHECK(physics->body(context, named(context, "sign")) == 0);
        CHECK(physics->body(context, {9999, 1}) == 0);

        kiln_body_facts facts{};
        REQUIRE(physics->facts(context, crate, &facts) == 1);
        CHECK(facts.entity.index == named(context, "crate").index);
        CHECK(facts.kind == KILN_LOOSE);
        CHECK(facts.mass == doctest::Approx(4.0));
        CHECK(facts.center[1] == doctest::Approx(5.0));
        const auto kind = [&](const char* name) {
            CHECK(physics->facts(context, physics->body(context, named(context, name)), &facts) ==
                  1);
            return facts.kind;
        };
        CHECK(kind("ground") == KILN_STILL);
        CHECK(facts.mass == 0.0f);
        CHECK(kind("lift") == KILN_DRIVEN);
        CHECK(kind("alarm") == KILN_SENSOR);

        const kiln_push push{{8, 0, 0}, {0, 1, 0}};
        CHECK(physics->push(context, &crate, &push, 1) == 1);
        const kiln_motion motion = motion_of(context, crate);
        CHECK(motion.velocity[0] == doctest::Approx(2.0));
        CHECK(motion.spin[1] > 0.0f);
    });
    const kiln::World& world = game.simulation->world();
    const auto place = [&] { return glm::vec3(world.world_matrix(world.find("crate"))[3]); };
    CHECK(place().x == doctest::Approx(2.0 / 60.0));
    game.once([&](kiln_context* context) {
        const uint64_t bodies[] = {crate, 12345, physics->body(context, named(context, "ground"))};
        kiln_motion motions[3] = {motion_of(context, crate)};
        CHECK(physics->read(context, bodies, motions, 3) == 2);
        motions[0].position[1] = 20.0f;
        motions[0].velocity[0] = 0.0f;
        motions[1].rotation[3] = 1.0f;
        CHECK(physics->write(context, bodies, motions, 3) == 1);
        // The entity is there at once, for whatever comes next in this tick.
        CHECK(place().y == doctest::Approx(20.0));
    });
    game.run(1);
    CHECK(place().y == doctest::Approx(20.0));
    CHECK(place().x == doctest::Approx(2.0 / 60.0).epsilon(0.01));
    CHECK(game.errors.empty());
}

TEST_CASE("bodies that an extension adds belong to their entity") {
    PhysicsGame game(kGround, acting<KILN_AFTER_ANIMATION>, R"(
        function on_collision(other) log("hit", other.name) end
        function find() return physics.raycast(vec3(0, 9, 0), vec3(0, -1, 0), 20) end
        function update()
            local hit = find()
            if hit then log("sees", hit.entity.name) end
            if #physics.overlap(vec3(0, 3, 0), 0.1) > 0 then log("inside") end
            if time.tick == 60 then entity:destroy() end
        end)");
    uint64_t added = 0;
    game.once([&](kiln_context* context) {
        kiln_body body = box(named(context, "owner"), {0, 3, 0}, 2.0f);
        const float center[] = {0, -0.25f, 0};
        const float inertia[] = {1, 2, 4};
        body.center = center;
        body.inertia = inertia;
        added = physics->add_body(context, &body);
        CHECK(added != 0);
        // Two of the same entity do not touch, unless both say so.
        CHECK(physics->add_body(context, &body) != added);
        kiln_body_facts facts{};
        REQUIRE(physics->facts(context, added, &facts) == 1);
        CHECK(facts.mass == doctest::Approx(2.0));
        CHECK(facts.center[1] == doctest::Approx(2.75));
        const kiln_push push{{0, 0, 0}, {1, 1, 1}};
        physics->push(context, &added, &push, 1);
        const kiln_motion motion = motion_of(context, added);
        CHECK(motion.position[1] == doctest::Approx(3.0));
        CHECK(motion.spin[0] == doctest::Approx(1.0));
        CHECK(motion.spin[1] == doctest::Approx(0.5));
        CHECK(motion.spin[2] == doctest::Approx(0.25));
    });
    game.run(1);
    const std::string seen = game.log();
    CHECK(seen.find("sees owner") != std::string::npos);
    CHECK(seen.find("inside") != std::string::npos);
    game.run(57);
    const std::string fallen = game.log();
    CHECK(fallen.find("hit ground") != std::string::npos);
    CHECK(fallen.find("hit owner") == std::string::npos);
    game.once([&](kiln_context* context) {
        CHECK(motion_of(context, added).position[1] == doctest::Approx(0.5).epsilon(0.1));
    });
    // They are gone with their entity.
    game.run(2);
    game.once([&](kiln_context* context) {
        kiln_motion motion{};
        CHECK(physics->read(context, &added, &motion, 1) == 0);
        CHECK(physics->remove_body(context, added) == 0);
        const kiln_body body = box({9999, 1}, {}, 1.0f);
        CHECK(physics->add_body(context, &body) == 0);
    });
    CHECK(game.errors.empty());
}

TEST_CASE("a body can change what it touches, and leave the world for a while") {
    PhysicsGame game(kGround);
    uint64_t body = 0;
    kiln_handling handling = usual();
    game.once([&](kiln_context* context) {
        const kiln_body made = box(named(context, "owner"), {0, 0.5f, 0}, 1.0f);
        body = physics->add_body(context, &made);
    });
    const auto height = [&] {
        float result = 0.0f;
        game.once([&](kiln_context* context) { result = motion_of(context, body).position[1]; });
        return result;
    };
    // Long enough to sleep.
    game.run(120);
    CHECK(height() == doctest::Approx(0.5).epsilon(0.05));
    const auto handle = [&] {
        game.once(
            [&](kiln_context* context) { CHECK(physics->handle(context, body, &handling) == 1); });
    };
    handling.absent = 1;
    handle();
    game.run(30);
    CHECK(height() == doctest::Approx(0.5).epsilon(0.05));
    game.once([&](kiln_context* context) {
        kiln_hit hit{};
        const float from[] = {0, 5, 0};
        const float to[] = {0, 0.1f, 0};
        CHECK(physics->ray(context, from, to, nullptr, &hit) == 0);
        // It can be moved while nobody sees it.
        kiln_motion motion = motion_of(context, body);
        motion.position[1] = 2.0f;
        CHECK(physics->write(context, &body, &motion, 1) == 1);
    });
    handling.absent = 0;
    handling.gravity = 0.0f;
    handle();
    game.run(30);
    CHECK(height() == doctest::Approx(2.0).epsilon(0.01));
    handling.gravity = 1.0f;
    handle();
    game.run(120);
    CHECK(height() == doctest::Approx(0.5).epsilon(0.05));
    handling.touches = KILN_LOOSE;
    handle();
    game.run(30);
    CHECK(height() < 0.0f);
    CHECK(game.errors.empty());
}

TEST_CASE("bodies can pass through each other") {
    PhysicsGame game(std::string(kGround) + R"(,
        "crate": {"transform": {"position": [0, 0.5, 0]}, "collider": {}, "rigid_body": {}})");
    uint64_t body = 0;
    uint64_t other = 0;
    game.once([&](kiln_context* context) {
        const kiln_body made = box(named(context, "owner"), {0, 1.55f, 0}, 1.0f);
        body = physics->add_body(context, &made);
        other = physics->body(context, named(context, "crate"));
    });
    const auto height = [&] {
        float result = 0.0f;
        game.once([&](kiln_context* context) { result = motion_of(context, body).position[1]; });
        return result;
    };
    const auto ignore = [&](int32_t ignored) {
        game.once([&](kiln_context* context) {
            CHECK(physics->ignore(context, body, other, ignored) == 1);
            CHECK(physics->ignore(context, body, 777, ignored) == 0);
        });
    };
    game.run(120);
    CHECK(height() == doctest::Approx(1.5).epsilon(0.05));
    ignore(1);
    game.run(60);
    CHECK(height() == doctest::Approx(0.5).epsilon(0.05));
    // It is pushed out again.
    ignore(0);
    game.run(60);
    game.once([&](kiln_context* context) {
        const kiln_motion a = motion_of(context, body);
        const kiln_motion b = motion_of(context, other);
        CHECK(glm::distance(glm::make_vec3(a.position), glm::make_vec3(b.position)) > 0.95f);
    });
    CHECK(game.errors.empty());
}

TEST_CASE("a joint limits, drives, and brakes each axis") {
    // The body hangs in the air, held at its center.
    for (const uint32_t axis : {0u, 1u, 2u}) {
        CAPTURE(axis);
        PhysicsGame game(kGround);
        uint64_t body = 0;
        uint64_t held = 0;
        kiln_drive drive{};
        game.once([&](kiln_context* context) {
            const kiln_body made = box(named(context, "owner"), {0, 5, 0}, 6.0f);
            body = physics->add_body(context, &made);
            kiln_joint spec = joint(0, {0, 5, 0}, body, {0, 0, 0});
            drive.low[axis] = -0.5f;
            drive.high[axis] = 1.0f;
            drive.speed[axis] = 2.0f;
            drive.strength[axis] = 50.0f;
            spec.drive = drive;
            held = physics->add_joint(context, &spec);
            CHECK(held != 0);
        });
        const auto turned = [&] {
            glm::vec3 result{};
            game.once([&](kiln_context* context) {
                const kiln_motion motion = motion_of(context, body);
                result = turn_of(motion);
                CHECK(motion.position[1] == doctest::Approx(5.0).epsilon(0.001));
            });
            return result;
        };
        const auto change = [&] {
            game.once([&](kiln_context* context) {
                CHECK(physics->drive(context, &held, &drive, 1) == 1);
            });
        };
        // Up to its speed at once, then up to the limit.
        game.run(14);
        CHECK(turned()[static_cast<int>(axis)] == doctest::Approx(0.5).epsilon(0.05));
        game.run(60);
        const glm::vec3 end = turned();
        CHECK(end[static_cast<int>(axis)] == doctest::Approx(1.0).epsilon(0.02));
        CHECK(end[static_cast<int>((axis + 1) % 3)] == doctest::Approx(0.0));
        // The other way, to the other limit.
        drive.speed[axis] = -2.0f;
        change();
        game.run(90);
        CHECK(turned()[static_cast<int>(axis)] == doctest::Approx(-0.5).epsilon(0.03));
        // A wider limit counts at once.
        drive.low[axis] = -1.5f;
        change();
        game.run(90);
        CHECK(turned()[static_cast<int>(axis)] == doctest::Approx(-1.5).epsilon(0.03));
        // As friction, it holds against less than its strength, and gives way to more.
        drive.speed[axis] = 0.0f;
        drive.high[axis] = 3.0f;
        change();
        const auto twist = [&](float torque) {
            act = [&, torque](kiln_context* context) {
                kiln_push push{};
                push.spin[axis] = torque / 60.0f;
                physics->push(context, &body, &push, 1);
            };
            game.run(30);
            act = nullptr;
        };
        twist(45.0f);
        CHECK(turned()[static_cast<int>(axis)] == doctest::Approx(-1.5).epsilon(0.03));
        twist(60.0f);
        CHECK(turned()[static_cast<int>(axis)] > -1.0f);
        CHECK(game.errors.empty());
    }
}

TEST_CASE("joints go with their bodies, and hold on when a body is made again") {
    PhysicsGame game(std::string(kGround) + R"(,
        "beam": {"transform": {"position": [0, 6, 0]}, "collider": {},
                 "rigid_body": {"type": "static"}})");
    uint64_t lamp = 0;
    uint64_t held = 0;
    game.once([&](kiln_context* context) {
        const kiln_body made = box(named(context, "owner"), {0, 5.2f, 0}, 1.0f, 0.5f);
        lamp = physics->add_body(context, &made);
        const uint64_t beam = physics->body(context, named(context, "beam"));
        const kiln_joint spec = joint(beam, {0, -0.4f, 0}, lamp, {0, 0.4f, 0});
        held = physics->add_joint(context, &spec);
        // Nothing can move here.
        CHECK(physics->remove_joint(context, 4711) == 0);
    });
    const auto height = [&] {
        float result = 0.0f;
        game.once([&](kiln_context* context) { result = motion_of(context, lamp).position[1]; });
        return result;
    };
    game.run(60);
    // They overlap, and do not push each other away.
    CHECK(height() == doctest::Approx(5.2).epsilon(0.001));
    kiln::World& world = game.simulation->world();
    world.get<kiln::Collider>(world.find("beam"))->friction = 0.9f;
    game.run(60);
    CHECK(height() == doctest::Approx(5.2).epsilon(0.001));
    // It lets go while the lamp is out of the world.
    const auto handle = [&](int32_t absent) {
        game.once([&](kiln_context* context) {
            kiln_handling handling = usual();
            handling.absent = absent;
            CHECK(physics->handle(context, lamp, &handling) == 1);
        });
    };
    handle(1);
    game.run(10);
    handle(0);
    game.run(10);
    CHECK(height() == doctest::Approx(5.2).epsilon(0.001));
    world.destroy(world.find("beam"));
    game.run(30);
    CHECK(height() < 5.0f);
    game.once([&](kiln_context* context) {
        const kiln_drive drive{};
        CHECK(physics->drive(context, &held, &drive, 1) == 0);
        CHECK(physics->remove_joint(context, held) == 0);
    });
    CHECK(game.errors.empty());
}

TEST_CASE("contacts carry the weight of what rests on them") {
    // Three boxes on each other, of 1, 2, and 3 kg from the top. All stay awake.
    PhysicsGame game(kGround);
    uint64_t boxes[3] = {};
    game.once([&](kiln_context* context) {
        for (int i = 0; i < 3; ++i) {
            kiln_body made = box(named(context, "owner"), {0, 0.5f + static_cast<float>(i), 0},
                                 static_cast<float>(3 - i));
            made.handling.touches |= KILN_OWN;
            made.handling.never_sleeps = 1;
            boxes[i] = physics->add_body(context, &made);
        }
    });
    game.run(120);
    const float tick = 9.81f / 60.0f;
    game.once([&](kiln_context* context) {
        const std::vector<kiln_contact> bottom = contacts_of(context, boxes[0]);
        REQUIRE(bottom.size() == 2);
        CHECK(bottom[0].entity.index == named(context, "ground").index);
        CHECK(bottom[0].body == physics->body(context, named(context, "ground")));
        CHECK(bottom[0].impulse[1] == doctest::Approx(6.0f * tick).epsilon(0.03));
        CHECK(bottom[0].normal[1] == doctest::Approx(1.0));
        CHECK(bottom[0].point[1] == doctest::Approx(0.0).epsilon(0.03));
        CHECK(bottom[1].body == boxes[1]);
        CHECK(bottom[1].impulse[1] == doctest::Approx(-3.0f * tick).epsilon(0.03));
        CHECK(bottom[1].normal[1] == doctest::Approx(-1.0));
        const std::vector<kiln_contact> top = contacts_of(context, boxes[2]);
        REQUIRE(top.size() == 1);
        CHECK(top[0].impulse[1] == doctest::Approx(1.0f * tick).epsilon(0.03));
        CHECK(contacts_of(context, 4711).empty());
    });
    CHECK(game.errors.empty());
}

TEST_CASE("contacts have friction, also while something slides") {
    PhysicsGame game(kGround);
    uint64_t body = 0;
    game.once([&](kiln_context* context) {
        kiln_body made = box(named(context, "owner"), {0, 0.5f, 0}, 2.0f);
        made.solid.size[1] = 0.2f;
        made.motion.position[1] = 0.1f;
        made.motion.velocity[0] = 6.0f;
        body = physics->add_body(context, &made);
    });
    game.run(10);
    const float tick = 9.81f / 60.0f;
    game.once([&](kiln_context* context) {
        const std::vector<kiln_contact> contacts = contacts_of(context, body);
        REQUIRE(contacts.size() == 1);
        CHECK(contacts[0].impulse[1] == doctest::Approx(2.0f * tick).epsilon(0.1));
        CHECK(contacts[0].impulse[0] == doctest::Approx(-0.5f * 2.0f * tick).epsilon(0.1));
        CHECK(contacts[0].impulse[2] == doctest::Approx(0.0));
    });
    CHECK(game.errors.empty());
}

TEST_CASE("contacts know how hard a hit was, at any speed") {
    // Slow enough to touch in the usual way, and so fast that it is stopped on its path.
    for (const float speed : {3.0f, 80.0f}) {
        CAPTURE(speed);
        PhysicsGame game(kGround, acting<KILN_AFTER_PHYSICS>);
        uint64_t ball = 0;
        uint64_t target = 0;
        glm::vec3 total{0.0f};
        glm::vec3 seen{0.0f};
        game.once([&](kiln_context* context) {
            kiln_body made = box(named(context, "owner"), {0, 5, 0}, 10.0f);
            made.handling.touches |= KILN_OWN;
            made.handling.gravity = 0.0f;
            target = physics->add_body(context, &made);
            made.solid.shape = KILN_BALL;
            made.solid.radius = 0.1f;
            made.mass = 1.0f;
            made.motion.position[0] = -3.0f;
            made.motion.velocity[0] = speed;
            ball = physics->add_body(context, &made);
        });
        act = [&](kiln_context* context) {
            for (const kiln_contact& contact : contacts_of(context, target)) {
                CHECK(contact.body == ball);
                if (total == glm::vec3(0.0f)) seen = glm::make_vec3(contact.velocity);
                total += glm::make_vec3(contact.impulse);
            }
        };
        game.run(90);
        act = nullptr;
        game.once([&](kiln_context* context) {
            // What the target got is what the contacts say.
            const float got = 10.0f * motion_of(context, target).velocity[0];
            CHECK(got == doctest::Approx(speed * 10.0f / 11.0f).epsilon(0.02));
            CHECK(total.x == doctest::Approx(got).epsilon(0.02));
            CHECK(seen.x == doctest::Approx(speed).epsilon(0.02));
        });
        CHECK(game.errors.empty());
    }
}

TEST_CASE("rays, sweeps, and overlaps find what they look for") {
    PhysicsGame game(std::string(kGround) + R"(,
        "wall": {"transform": {"position": [5, 1, 0]}, "collider": {"size": [1, 2, 10]}},
        "crate": {"transform": {"position": [3, 0.5, 0]}, "collider": {}, "rigid_body": {}},
        "zone": {"transform": {"position": [1, 0.5, 0]}, "collider": {"sensor": true}})");
    game.once([&](kiln_context* context) {
        const kiln_entity owner = named(context, "owner");
        const kiln_body made = box(owner, {0, 0.5f, 0}, 1.0f, 0.5f);
        const uint64_t own = physics->add_body(context, &made);
        const float from[] = {-2, 0.5f, 0};
        const float to[] = {8, 0.5f, 0};
        kiln_hit hit{};
        REQUIRE(physics->ray(context, from, to, nullptr, &hit) == 1);
        CHECK(hit.body == own);
        CHECK(hit.distance == doctest::Approx(1.75));
        CHECK(hit.normal[0] == doctest::Approx(-1.0));

        const kiln_entity ignored[] = {owner, named(context, "crate")};
        const auto found = [&](uint32_t kinds, uint32_t skipped) {
            const kiln_filter filter{kinds, ignored, skipped};
            if (physics->ray(context, from, to, &filter, &hit) == 0) return std::string("nothing");
            return std::string(core->name(context, hit.entity));
        };
        CHECK(found(KILN_LOOSE | KILN_STILL, 1) == "crate");
        CHECK(found(KILN_LOOSE | KILN_STILL, 2) == "wall");
        CHECK(found(KILN_LOOSE, 2) == "nothing");
        CHECK(found(KILN_STILL, 0) == "wall");
        CHECK(found(KILN_SENSOR, 0) == "zone");

        kiln_solid person{};
        person.shape = KILN_CAPSULE;
        person.radius = 0.3f;
        person.height = 1.8f;
        const float turn[] = {0, 0, 0, 1};
        const kiln_filter walls{KILN_STILL, nullptr, 0};
        // Standing on the ground does not stop it from walking.
        const float stand[] = {0, 0.9f, 0};
        const float walk[] = {10, 0, 0};
        REQUIRE(physics->sweep(context, &person, stand, turn, walk, &walls, &hit) == 1);
        CHECK(core->name(context, hit.entity) == std::string("wall"));
        CHECK(hit.distance == doctest::Approx(4.2));
        CHECK(hit.point[0] == doctest::Approx(4.5));
        CHECK(hit.normal[0] == doctest::Approx(-1.0));
        const float down[] = {0, -1, 0};
        REQUIRE(physics->sweep(context, &person, stand, turn, down, &walls, &hit) == 1);
        CHECK(core->name(context, hit.entity) == std::string("ground"));
        CHECK(hit.distance == doctest::Approx(0.0));
        const float up[] = {0, 1, 0};
        CHECK(physics->sweep(context, &person, stand, turn, up, &walls, &hit) == 0);

        const kiln_hit* hits = nullptr;
        uint32_t count = 0;
        const float corner[] = {4.3f, 0.7f, 0};
        physics->overlap(context, &person, corner, turn, nullptr, &hits, &count);
        REQUIRE(count == 2);
        CHECK(core->name(context, hits[0].entity) == std::string("ground"));
        CHECK(hits[0].distance == doctest::Approx(0.2));
        CHECK(hits[0].normal[1] == doctest::Approx(1.0));
        CHECK(core->name(context, hits[1].entity) == std::string("wall"));
        CHECK(hits[1].distance == doctest::Approx(0.1));

        // A pyramid whose tip is up.
        const float points[] = {-1, 0, -1, 1, 0, -1, 1, 0, 1, -1, 0, 1, 0, 2, 0};
        kiln_solid pyramid{};
        pyramid.shape = KILN_HULL;
        pyramid.points = points;
        pyramid.point_count = 5;
        const float high[] = {10, 6, 10};
        const float drop[] = {0, -9, 0};
        REQUIRE(physics->sweep(context, &pyramid, high, turn, drop, nullptr, &hit) == 1);
        CHECK(hit.distance == doctest::Approx(6.0).epsilon(0.01));
    });
    CHECK(game.errors.empty());
}

TEST_CASE("a driven body carries others, and nothing stops it") {
    PhysicsGame game(std::string(kGround) + R"(,
        "crate": {"transform": {"position": [0, 1.7, 0]}, "collider": {}, "rigid_body": {}})");
    uint64_t lift = 0;
    game.once([&](kiln_context* context) {
        kiln_body made = box(named(context, "owner"), {0, 1, 0}, 0.0f);
        made.solid.size[1] = 0.2f;
        made.motion.velocity[1] = 1.0f;
        lift = physics->add_body(context, &made);
    });
    game.run(119);
    game.once([&](kiln_context* context) {
        CHECK(motion_of(context, lift).position[1] == doctest::Approx(3.0).epsilon(0.01));
        const uint64_t crate = physics->body(context, named(context, "crate"));
        CHECK(motion_of(context, crate).position[1] == doctest::Approx(3.6).epsilon(0.02));
        kiln_body_facts facts{};
        physics->facts(context, lift, &facts);
        CHECK(facts.kind == KILN_DRIVEN);
        CHECK(facts.mass == 0.0f);
    });
    CHECK(game.errors.empty());
}

TEST_CASE("bodies and joints that make no sense are refused") {
    const std::pair<const char*, std::function<void(kiln_context*, kiln_body&, kiln_joint&)>>
        mistakes[] = {
            {"no valid shape", [](auto*, kiln_body& b, auto&) { b.solid.size[1] = 0.0f; }},
            {"no valid shape", [](auto*, kiln_body& b, auto&) { b.solid.shape = 9; }},
            {"no valid shape", [](auto*, kiln_body& b, auto&) { b.solid.shape = KILN_HULL; }},
            {"motion of a body", [](auto*, kiln_body& b, auto&) { b.motion.rotation[3] = 0; }},
            {"motion of a body", [](auto*, kiln_body& b, auto&) { b.motion.spin[2] = NAN; }},
            {"mass of a body", [](auto*, kiln_body& b, auto&) { b.mass = -1.0f; }},
            {"handling of a body", [](auto*, kiln_body& b, auto&) { b.handling.friction = -1; }},
            {"drive of a joint", [](auto*, auto&, kiln_joint& j) { j.drive.high[1] = INFINITY; }},
            {"no valid place", [](auto*, auto&, kiln_joint& j) { j.b_position[0] = NAN; }},
            {"nothing to move", [](auto*, auto&, kiln_joint& j) { j.a = j.b; }},
        };
    for (const auto& [message, spoil] : mistakes) {
        CAPTURE(message);
        PhysicsGame game(kGround);
        game.once([&](kiln_context* context) {
            const kiln_body good = box(named(context, "owner"), {0, 3, 0}, 1.0f);
            kiln_body body = good;
            const uint64_t made = physics->add_body(context, &good);
            kiln_joint spec = joint(0, {0, 3, 0}, made, {0, 0, 0});
            spoil(context, body, spec);
            CHECK((physics->add_body(context, &body) == 0 ||
                   physics->add_joint(context, &spec) == 0));
        });
        CHECK(game.error().find(message) != std::string::npos);
    }
}

TEST_CASE("a library lets a chain of bones hang") {
    Project project("dangle");
    // Four bones that stick out to the side, of half a meter each.
    project.write("tail.rig.json", R"({"bones": {
        "hip": {"position": [0, 3, 0]},
        "a": {"parent": "hip", "position": [0.5, 3, 0]},
        "b": {"parent": "a", "position": [1, 3, 0]},
        "c": {"parent": "b", "position": [1.5, 3, 0], "tail": [2, 3, 0]}}})");
    const auto run = [&](const std::string& dangle, const std::string& test) {
        project.write("main.scene.json", R"({"entities": {
            "cat": {"mesh": {"source": "cube", "rig": "tail.rig.json"}, "transform": {}, "dangle": )" +
                                             dangle + R"(},
            "at_c": {"parent": "cat", "bone_attachment": {"bone": "c"}, "transform": {}},
            "tip": {"parent": "at_c", "transform": {"position": [0.5, 0, 0]}},
            "shelf": {"transform": {"position": [0.5, -9, 0]}, "collider": {"size": [4, 0.2, 4]}}
        }})");
        project.write("a.test.lua", "function test_it()\n" + test + "\nend");
        return project.kiln({"test"});
    };
    const Output hanging = run(R"({"bone": "a", "bend": 100})", R"(
        local tip, cat = world.find("tip"), world.find("cat")
        step(1)
        expect(tip.world_position.x > 1.9)
        step(600)
        -- It hangs down from the hip, and is as long as before.
        expect(math.abs(tip.world_position.x - 0.5) < 0.1, tostring(tip.world_position))
        expect(math.abs(tip.world_position.y - 1.5) < 0.05, tostring(tip.world_position))
        -- It stays behind when the cat runs, and then follows.
        for i = 1, 60 do
            cat.transform.position = cat.transform.position + vec3(0.1, 0, 0)
            step(1)
        end
        expect(tip.world_position.x < cat.transform.position.x + 0.3, tostring(tip.world_position))
        step(600)
        expect(math.abs(tip.world_position.x - 6.5) < 0.1, tostring(tip.world_position)))");
    CHECK_MESSAGE(hanging.code == 0, hanging.out, hanging.err);
    const Output lying = run(R"({"bone": "a", "bend": 100})", R"(
        world.find("shelf").transform.position = vec3(0.5, 2.4, 0)
        step(600)
        local at_c = world.find("at_c").world_position
        expect(math.abs(at_c.y - 2.55) < 0.02, tostring(at_c)))");
    CHECK_MESSAGE(lying.code == 0, lying.out, lying.err);
    const Output bad = run(R"({"bone": "z"})", "step(1)");
    CHECK(bad.code != 0);
    CHECK((bad.out + bad.err).find("no bone") != std::string::npos);
}
