#include "kiln/sim/simulation.h"
#include "kiln/assets/waves.h"

#include <doctest/doctest.h>

#include <map>

#include "kiln/core/text.h"
#include "kiln/render/image_io.h"
#include "kiln/scene/project.h"
#include "temp_folder.h"

namespace {

// Runs a scene whose scripts are given as text.
struct Game {
    // The scripts can be any other files too.
    Game(const std::string& scene, const std::map<std::string, std::string>& scripts,
         uint32_t seed = 1, const kiln::ProjectSettings& settings = {}) {
        for (const auto& [name, text] : scripts) {
            REQUIRE_FALSE(kiln::write_file(folder.path / name, text).has_value());
        }
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", scene).has_value());
        kiln::Errors problems;
        auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", problems);
        for (const kiln::Error& error : problems) FAIL(error.message);
        simulation =
            std::make_unique<kiln::Simulation>(std::move(world), folder.path, settings, seed);
    }

    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) simulation->step(errors);
    }
    glm::vec3 position(const std::string& name) {
        return simulation->world().get<kiln::Transform>(simulation->world().find(name))->position;
    }
    std::string log() {
        std::string all;
        for (const std::string& line : simulation->scripts().take_log()) all += line + "\n";
        return all;
    }

    TempFolder folder;
    std::unique_ptr<kiln::Simulation> simulation;
    kiln::Errors errors;
};

const std::string kOneScript =
    R"({"entities": {"a": {"transform": {}, "script": {"source": "a.lua"}}}})";

// The message of the first error raised by this script.
std::string error_of(const std::string& script) {
    Game game(kOneScript, {{"a.lua", script}});
    game.run(3);
    REQUIRE(game.errors.size() == 1);
    CHECK(game.errors[0].file == "a.lua");
    CHECK(game.errors[0].line > 0);
    return game.errors[0].message;
}

}  // namespace

TEST_CASE("a script moves its entity") {
    Game game(kOneScript, {{"a.lua", R"(
        function start() speed = 60 end
        function update(dt)
            entity.transform.position = entity.transform.position + vec3(speed, 0, 0) * dt
        end)"}});
    game.run(10);
    CHECK(game.errors.empty());
    CHECK(game.position("a").x == doctest::Approx(10.0));
}

TEST_CASE("text that is not UTF-8 cannot get into components or the log") {
    Game game(kOneScript, {{"a.lua", R"(
        function start()
            entity:add("text", {value = "a\xff"})
            log("b\xff")
        end)"}});
    game.run(1);
    CHECK(game.errors.empty());
    CHECK(game.log() == "b\uFFFD\n");
    const kiln::World& world = game.simulation->world();
    CHECK(kiln::scene_to_json(world).dump().find("a\uFFFD") != std::string::npos);
}

TEST_CASE("each entity has its own script variables, and shared is shared") {
    Game game(R"({"entities": {
        "a": {"script": {"source": "a.lua"}}, "b": {"script": {"source": "a.lua"}}}})",
              {{"a.lua", R"(
        count = 0
        function update() count = count + 1; shared.total = (shared.total or 0) + 1
            if time.tick == 1 then log(entity.name, count, shared.total) end end)"}});
    game.run(2);
    CHECK(game.log() == "a 2 3\nb 2 4\n");
}

TEST_CASE("scripts create, find, call, and destroy entities") {
    Game game(kOneScript, {{"a.lua", R"(
        function start()
            local b = world.spawn("b", {transform = {position = {1, 2, 3}}, script = {source = "b.lua"}})
            b.parent = entity
            log(b.transform.position, world.find("b") == b, world.find("nope"), b.light)
        end
        function update()
            local b = world.find("b")
            if time.tick == 1 then log(b:call("add", 2, 3)) end
            if time.tick == 2 then b:destroy(); log(b.alive, world.find("b")) end
        end)"},
                           {"b.lua", "function add(x, y) return x + y end"}});
    game.run(3);
    for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
    CHECK(game.log() == "vec3(1, 2, 3) true nil nil\n5\nfalse nil\n");
}

TEST_CASE("script mistakes explain themselves") {
    CHECK(error_of("function update() entity.transform.position.x = 1 end")
              .find("assign a whole new vec3") != std::string::npos);
    CHECK(error_of("function update() entity.transform.postion = vec3() end")
              .find("did you mean \"position\"?") != std::string::npos);
    CHECK(error_of("function update() entity.transform.position = 5 end")
              .find("must be an array of 3 numbers") != std::string::npos);
    CHECK(error_of("function update() input.down('lefft') end").find("did you mean \"left\"?") !=
          std::string::npos);
    CHECK(error_of("function update() entity:destroy(); entity:destroy() end").find("destroyed") !=
          std::string::npos);
    CHECK(error_of("function update( end").find("expected") != std::string::npos);
    CHECK(error_of("function update() os.exit() end").find("os") != std::string::npos);
    CHECK(error_of("function update() while true do end end").find("too long") !=
          std::string::npos);
}

// The names of all entities move in memory when there are many new ones.
TEST_CASE(
    "a mistake is reported with the right name after a script created or destroyed entities") {
    const std::string many = "for i = 1, 500 do world.spawn('new' .. i, {transform = {}}) end ";
    for (const std::string& script :
         {"function update() " + many + "nothing() end", many + "nothing()",
          "function start() " + many + "nothing() end",
          std::string("function update() entity:destroy(); nothing() end"),
          "function update() entity:destroy(); " + many + "nothing() end"}) {
        Game game(kOneScript, {{"a.lua", script}});
        game.run(1);
        REQUIRE(game.errors.size() == 1);
        CHECK(game.errors[0].message.find("nothing") != std::string::npos);
        CHECK(game.errors[0].hint == "while running the script of \"a\"");
    }
}

TEST_CASE("key presses reach scripts for exactly one tick") {
    Game game(kOneScript, {{"a.lua", R"(
        function update()
            if input.pressed("space") then log("pressed", time.tick) end
            if input.down("space") then log("down", time.tick) end
            if input.released("space") then log("released", time.tick) end
        end)"}});
    kiln::Errors errors;
    const auto keys =
        kiln::InputScript::parse("# jump\n1 press space\n3 release space\n", "k", errors);
    REQUIRE(errors.empty());
    for (int i = 0; i < 5; ++i) {
        keys.apply(game.simulation->tick(), game.simulation->input());
        game.run(1);
    }
    CHECK(game.log() == "pressed 1\ndown 1\ndown 2\nreleased 3\n");

    kiln::InputScript::parse("1 press spce\nx tap a\n2 hold a\n", "keys.txt", errors);
    REQUIRE(errors.size() == 3);
    CHECK(errors[0].hint == "did you mean \"space\"?");
    CHECK(errors[1].line == 2);
}

const std::string kFallingBox = R"({"entities": {
    "floor": {"transform": {"position": [0, -0.5, 0]}, "collider": {"size": [20, 1, 20]}},
    "box": {"transform": {"position": [0, 3, 0], "rotation": [10, 20, 30]}, "collider": {},
            "rigid_body": {}, "script": {"source": "a.lua"}}}})";

TEST_CASE("a falling box lands on the floor and reports the collision") {
    Game game(kFallingBox,
              {{"a.lua", "function on_collision(other) log('hit ' .. other.name) end"}});
    game.run(6);
    // Free fall for 0.1 seconds, integrated in 6 steps.
    CHECK(game.position("box").y == doctest::Approx(3.0 - 9.81 * 21.0 / 3600.0).epsilon(0.001));
    game.run(300);
    CHECK(game.errors.empty());
    CHECK(game.position("box").y == doctest::Approx(0.5).epsilon(0.05));
    CHECK(game.log().starts_with("hit floor\n"));
}

TEST_CASE("scripts control bodies and cast rays") {
    Game game(kFallingBox, {{"a.lua", R"(
        function start()
            entity:set_velocity(vec3(2, 0, 0))
            local hit = physics.raycast(vec3(5, 5, 0), vec3(0, -1, 0), 100)
            log(hit.entity.name, string.format('%.3f', hit.distance))
        end
        function update()
            if time.tick == 30 then entity.transform.position = vec3(0, 10, 0) end
        end)"}});
    game.run(30);
    CHECK(game.log() == "floor 5.000\n");
    CHECK(game.position("box").x == doctest::Approx(1.0).epsilon(0.05));
    game.run(1);
    CHECK(game.position("box").y > 9.0f);
}

TEST_CASE("a body that a script lets go of keeps the speed it gets in the same tick") {
    Game game(R"({"entities": {
        "box": {"transform": {}, "collider": {}, "rigid_body": {"type": "static"},
                "script": {"source": "a.lua"}}}})",
              {{"a.lua", R"(
        function update()
            if time.tick ~= 5 then return end
            entity.rigid_body.type = "dynamic"
            entity:set_velocity(vec3(6, 0, 0))
        end)"}});
    game.run(5);
    CHECK(game.position("box").x == 0.0f);
    game.run(30);
    CHECK(game.errors.empty());
    CHECK(game.position("box").x == doctest::Approx(3.0).epsilon(0.05));
}

TEST_CASE("slow motion changes how far things get, and standing still stops them") {
    const auto fall = [](const std::string& scale) {
        Game game(kFallingBox, {{"a.lua", "function start() time.scale = " + scale + R"( end
            function update(dt)
                if time.tick == 20 then log(string.format("%.3f %.3f", dt / time.dt, time.seconds)) end
            end)"}});
        const float top = game.position("box").y;
        game.run(21);
        CHECK(game.errors.empty());
        return std::pair(top - game.position("box").y, game.log());
    };
    const auto [normal, normal_log] = fall("1");
    const auto [slow, slow_log] = fall("0.5");
    CHECK(normal_log == "1.000 0.333\n");
    // The first tick still ran at full speed.
    CHECK(slow_log == "0.500 0.175\n");
    CHECK(slow < normal * 0.35f);
    CHECK(slow > normal * 0.2f);
    const auto [still, still_log] = fall("0");
    CHECK(still < 0.01f);
    CHECK(still_log == "0.000 0.017\n");
    CHECK(fall("'fast'").first < 0.01f);
    // More than 2 would be too much for the physics.
    CHECK(fall("50").second == fall("2").second);
}

TEST_CASE("nothing glides over a cut") {
    Game game(kOneScript, {{"a.lua", R"(
        function update()
            entity.transform.position = vec3(time.tick, 0, 0)
            if time.tick == 2 then world.cut() end
        end)"}});
    const auto between = [&] {
        kiln::World& world = game.simulation->world();
        world.set_blend(0.5f);
        const float x = world.world_matrix(world.find("a"))[3].x;
        world.set_blend(1.0f);
        return x;
    };
    game.run(2);
    CHECK(between() == doctest::Approx(0.5f));
    CHECK(game.simulation->world().cuts() == 0);
    game.run(1);
    CHECK(between() == doctest::Approx(2.0f));
    CHECK(game.simulation->world().cuts() == 1);
    game.run(1);
    CHECK(between() == doctest::Approx(2.5f));
}

TEST_CASE("a kinematic body pushes, and a sensor does not") {
    const std::string scene = R"({"entities": {
        "wall": {"transform": {}, "collider": {"sensor": SENSOR}, "rigid_body": {"type": "kinematic"},
                 "script": {"source": "a.lua"}},
        "ball": {"transform": {"position": [2, 0, 0]}, "collider": {"shape": "sphere"},
                 "rigid_body": {"gravity": 0}}}})";
    const std::string script =
        "function update() entity.transform.position = vec3(time.seconds * 4, 0, 0) end";
    const auto run = [&](const char* sensor) {
        std::string text = scene;
        text.replace(text.find("SENSOR"), 6, sensor);
        Game game(text, {{"a.lua", script}});
        game.run(60);
        return game.position("ball").x;
    };
    CHECK(run("false") > 4.0f);
    CHECK(run("true") == doctest::Approx(2.0));
}

TEST_CASE("the same game always ends in the same state, and the seed changes it") {
    const auto play = [](uint32_t seed) {
        Game game(R"({"entities": {"floor": {"collider": {"size": [50, 1, 50]}},
                      "a": {"script": {"source": "a.lua"}}}})",
                  {{"a.lua", R"(
            function update()
                if time.tick < 40 then
                    world.spawn("box" .. time.tick, {collider = {}, rigid_body = {},
                        transform = {position = vec3(math.random(), 2 + time.tick, math.random())}})
                end
            end)"}},
                  seed);
        game.run(240);
        CHECK(game.errors.empty());
        return kiln::format_json(kiln::scene_to_json(game.simulation->world()));
    };
    const std::string first = play(1);
    CHECK(play(1) == first);
    CHECK(play(2) != first);
}

TEST_CASE("actions combine keys, buttons, and axes") {
    kiln::ProjectSettings settings;
    settings.actions = {{"jump", {"space", "pad1_a"}}, {"steer", {"pad1_left_x", "d", "-a"}}};
    Game game(kOneScript, {{"a.lua", R"(
        function update()
            if input.pressed("jump") then log("jump") end
            if input.released("jump") then log("land") end
            if input.value("steer") ~= 0 then log(input.value("steer"), input.down("steer")) end
        end)"}},
              1, settings);
    kiln::Input& input = game.simulation->input();
    input.press("space");
    game.run(1);
    // Still held by the other button, so nothing changes.
    input.press("pad1_a");
    input.release("space");
    game.run(1);
    input.release("pad1_a");
    game.run(1);
    CHECK(game.log() == "jump\nland\n");

    input.set_axis("pad1_left_x", -0.25f);
    game.run(1);
    input.press("a");
    game.run(1);
    input.press("d");
    game.run(1);
    CHECK(game.log() == "-0.25 false\n-1.0 true\n-0.25 false\n");
    CHECK(game.errors.empty());
}

TEST_CASE("names of actions, keys, and axes are checked") {
    CHECK(error_of("function update() input.down('jmup') end")
              .find("there is no key or action \"jmup\"") != std::string::npos);

    TempFolder folder;
    REQUIRE_FALSE(
        kiln::write_file(folder.path / "a.scene.json", R"({"entities": {}})").has_value());
    REQUIRE_FALSE(kiln::write_file(folder.path / "project.json", R"({
        "name": "x", "main_scene": "a.scene.json",
        "actions": {"space": ["a"], "steer": ["-pad1_left_y", "pad1_left_yy"]}})")
                      .has_value());
    kiln::Errors errors;
    kiln::load_project(folder.path, errors);
    REQUIRE(errors.size() == 2);
    CHECK(errors[0].message == "action \"space\" has the name of a key");
    CHECK(errors[1].message == "action \"steer\" uses \"pad1_left_yy\", which does not exist");
    CHECK(errors[1].hint.find("pad1_left_y") != std::string::npos);

    const kiln::InputScript script = kiln::InputScript::parse(
        "3 axis pad2_right_trigger 0.5\n4 axis pad9_left_x 1\n", "f", errors);
    REQUIRE(errors.size() == 3);
    CHECK(errors[2].line == 2);
    kiln::Input input;
    script.apply(3, input);
    CHECK(input.value("pad2_right_trigger") == 0.5f);
}

const std::string kLamp = R"({"entities": {
    "post": {"transform": {"position": [0, 1, 0]}, "mesh": {"source": "cube"}},
    "bulb": {"parent": "post", "transform": {"position": [0, 2, 0]}, "light": {"type": "point"}},
    "glow": {"parent": "bulb", "transform": {"position": [0, 0.5, 0]}}
}})";

TEST_CASE("scenes and scripts make copies of a prefab") {
    Game game(R"({"entities": {
        "lamp": {"prefab": "lamp.prefab.json", "transform": {"position": [5, 0, 0]}},
        "main": {"script": {"source": "a.lua"}}}})",
              {{"lamp.prefab.json", kLamp}, {"a.lua", R"(
        function start()
            local new = world.spawn("second", {prefab = "lamp.prefab.json",
                transform = {scale = {2, 2, 2}}})
            log(new.transform.position, new.transform.scale, new.mesh.source)
            log(new:child("glow").world_position, world.find("lamp/bulb").world_position)
            log(pcall(world.spawn, "second", {prefab = "lamp.prefab.json"}))
            log(pcall(world.spawn, "third", {prefab = "lmap.prefab.json"}))
            log(world.find("third"))
        end)"}});
    game.run(1);
    for (const kiln::Error& error : game.errors) CHECK(error.message == "");
    const std::string log = game.log();
    CHECK(log.find("vec3(0, 1, 0) vec3(2, 2, 2) cube\nvec3(0, 6, 0) vec3(5, 2, 0)\n") == 0);
    CHECK(log.find("the entity name \"second\" is already used") != std::string::npos);
    CHECK(log.find("there is no prefab \"lmap.prefab.json\"") != std::string::npos);
    CHECK(log.ends_with("nil\n"));
}

TEST_CASE("saving a scene keeps its prefabs") {
    TempFolder folder;
    REQUIRE_FALSE(kiln::write_file(folder.path / "lamp.prefab.json", kLamp).has_value());
    REQUIRE_FALSE(kiln::write_file(folder.path / "street.prefab.json", R"({"entities": {
        "street": {}, "left": {"parent": "street", "prefab": "lamp.prefab.json"}}})")
                      .has_value());
    const std::string text = R"({"entities": {
        "town": {},
        "a": {"parent": "town", "prefab": "street.prefab.json"},
        "b": {"prefab": "lamp.prefab.json", "transform": {"position": [5, 0, 0]}}}})";
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", text).has_value());
    kiln::Errors errors;
    const auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
    for (const kiln::Error& error : errors) FAIL(error.message);
    CHECK(world->alive(world->find("a/left/glow")));
    CHECK(kiln::scene_to_json(*world) == kiln::Json::parse(text));

    // New entities do not inherit anything from the copies whose place they take.
    world->destroy(world->find("town"));
    world->destroy(world->find("b"));
    CHECK(world->entities().empty());
    for (const char* name : {"1", "2", "3", "4", "5", "6"}) REQUIRE(world->create(name).ok());
    CHECK(kiln::scene_to_json(*world)["entities"].size() == 6);
}

TEST_CASE("mistakes in prefabs are found") {
    TempFolder folder;
    const auto first_error = [&](const std::string& prefab) {
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.prefab.json", prefab).has_value());
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json",
                                       R"({"entities": {"a": {"prefab": "a.prefab.json"}}})")
                          .has_value());
        kiln::Errors errors;
        kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
        REQUIRE_FALSE(errors.empty());
        return errors[0].message;
    };
    CHECK(first_error(R"({"entities": {"a": {}, "b": {}}})") ==
          "a prefab can only have one entity without a parent");
    CHECK(first_error(R"({"entities": {}})") == "a prefab needs one entity without a parent");
    CHECK(first_error(R"({"entities": {"a": {"prefab": "a.prefab.json"}}})") ==
          "prefabs are nested too deeply");
}

TEST_CASE("a script can change the scene") {
    Game game(kOneScript,
              {{"b.scene.json", R"({"entities": {
        "b": {"transform": {"position": [1, 2, 3]}, "script": {"source": "b.lua"}}}})"},
               {"a.lua", R"(
        function start() shared.score = 7; world.load_scene("b.scene.json") end
        function update() log("a", world.find("b")) end)"},
               {"b.lua", "function start() log('b', shared.score, world.find('a')) end"}});
    game.run(3);
    CHECK(game.errors.empty());
    CHECK(game.log() == "a nil\nb 7 nil\n");
    CHECK(error_of("world.load_scene('c.scene.json')").find("there is no scene \"c.scene.json\"") !=
          std::string::npos);
}

TEST_CASE("bodies are ready as soon as a script uses them") {
    // In a scene that was just loaded, and for something that was just created.
    const std::string floor = R"("floor": {"transform": {"position": [0, -1, 0]}, "collider": {}})";
    Game game(kOneScript, {{"b.scene.json", R"({"entities": {)" + floor + R"(,
        "b": {"script": {"source": "b.lua"}}}})"},
                           {"a.lua", "function start() world.load_scene('b.scene.json') end"},
                           {"b.lua", R"(
        function start()
            local below = physics.raycast(vec3(0, 5, 0), vec3(0, -1, 0))
            log(below and below.entity.name)
            local ball = world.spawn("ball", {collider = {shape = "sphere"}, transform = {position = {0, 9, 0}},
                                              rigid_body = {gravity = 0, damping = 0}})
            ball:set_velocity(vec3(6, 0, 0))
            log(ball:velocity().x)
        end)"}});
    game.run(12);
    CHECK(game.errors.empty());
    CHECK(game.log() == "floor\n6.0\n");
    // Gone ahead in all ticks but the one that loaded the scene.
    CHECK(game.position("ball").x == doctest::Approx(6.0f * 11 / 60).epsilon(0.001));
}

TEST_CASE("the mouse points at things in the world") {
    Game game(R"({"entities": {
        "camera": {"transform": {"position": [0, 2, 0], "rotation": [0, 90, 0]}, "camera": {"fov": 90}},
        "target": {"transform": {"position": [-10, 12, 0]}, "collider": {}},
        "a": {"script": {"source": "a.lua"}}}})",
              {{"a.lua", R"(
        function update()
            local origin, direction = input.mouse_ray()
            local hit = physics.raycast(origin, direction)
            log(origin.y, string.format("%.2f %.2f", direction.x, direction.y), hit and hit.entity.name)
        end)"}});
    game.simulation->ui().set_screen({800, 400});
    game.simulation->input().move_mouse({400, 0});  // the middle of the upper edge
    game.run(1);
    game.simulation->input().move_mouse({400, 200});
    game.run(1);
    CHECK(game.errors.empty());
    CHECK(game.log() == "2.0 -0.71 0.71 target\n2.0 -1.00 0.00 nil\n");
}

TEST_CASE("directions and places are relative to an entity") {
    Game game(R"({"entities": {
        "base": {"transform": {"position": [0, 1, 0], "rotation": [0, 90, 0], "scale": [2, 2, 2]}},
        "a": {"parent": "base", "transform": {"position": [1, 0, 0]},
              "script": {"source": "a.lua"}}}})",
              {{"a.lua", R"(
        function start()
            local function near(a, b) return (a - b):length() < 0.0001 end
            assert(near(entity:forward(), vec3(-1, 0, 0)))
            assert(near(entity:right(), vec3(0, 0, -1)))
            assert(near(entity:to_world(vec3(0, 0, 0)), vec3(0, 1, -2)))
            assert(near(entity:to_local(vec3(0, 3, -2)), vec3(0, 1, 0)))
            entity:look_at(vec3(0, 1, 8))
            assert(near(entity:forward(), vec3(0, 0, 1)))
            entity:look_at(vec3(0, -9, -2))
            assert(near(entity:forward(), vec3(0, -1, 0)))
            log("done")
        end)"}});
    game.run(1);
    for (const kiln::Error& error : game.errors) CHECK(error.message == "");
    CHECK(game.log() == "done\n");
}

TEST_CASE("bodies stand on meshes, and hulls can move") {
    // The built-in cube is 1 m wide, so this one reaches up to y = 0.
    Game game(R"({"entities": {
        "floor": {"transform": {"position": [0, -5, 0], "scale": [10, 10, 10]},
                  "mesh": {"source": "cube"}, "collider": {"shape": "mesh"}},
        "box": {"transform": {"position": [0, 3, 0]}, "rigid_body": {},
                "collider": {"shape": "hull", "source": "cube"}}}})",
              {});
    game.run(180);
    CHECK(game.position("box").y == doctest::Approx(0.5).epsilon(0.02));
    CHECK(game.simulation->scripts().take_log().empty());

    TempFolder folder;
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", R"({"entities": {
        "a": {"mesh": {"source": "cube"}, "collider": {"shape": "mesh"}, "rigid_body": {}},
        "b": {"collider": {"shape": "hull"}}, "c": {"vehicle": {}}}})")
                      .has_value());
    kiln::Errors errors;
    kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
    REQUIRE(errors.size() == 3);
    CHECK(errors[0].message == "a collider with the shape \"mesh\" cannot move");
    CHECK(errors[1].message == "the collider has no mesh \"\"");
    CHECK(errors[2].message == "a vehicle needs a dynamic rigid_body");
}

TEST_CASE("scripts turn bodies, find what is near, and learn how hard things hit") {
    Game game(R"({"entities": {
        "floor": {"transform": {"position": [0, -0.5, 0], "scale": [20, 1, 20]}, "collider": {}},
        "ball": {"transform": {"position": [0, 5.5, 0]}, "script": {"source": "ball.lua"},
                 "collider": {"shape": "sphere", "radius": 0.5}, "rigid_body": {"damping": 0}},
        "top": {"transform": {"position": [6, 3, 0]}, "script": {"source": "top.lua"},
                "collider": {}, "rigid_body": {"gravity": 0, "angular_damping": 0}}}})",
              {{"ball.lua", R"(
        function on_collision(other, point, speed)
            if done then return end
            done = true
            log(other.name, math.abs(point.y) < 0.1, speed > 9 and speed < 10.5)
        end)"},
               {"top.lua", R"(
        function start()
            entity:set_angular_velocity(vec3(0, 2, 0))
        end
        function update()
            if time.tick == 1 then
                log(entity:angular_velocity())
                for _, near in ipairs(physics.overlap(vec3(3, 2, 0), 4.6)) do log(near.name) end
                -- Pushing down on the right side turns it clockwise, seen from the front.
                entity:set_angular_velocity(vec3(0, 0, 0))
                entity:push(vec3(0, -0.1, 0), entity:to_world(vec3(0.5, 0, 0)))
            elseif time.tick == 2 then
                log(entity:angular_velocity().z < -0.1)
                local below = physics.raycast(vec3(6, 3, 0), vec3(0, -1, 0), 9, entity)
                log(below.entity.name, below.normal)
            end
        end)"}});
    game.run(120);
    for (const kiln::Error& error : game.errors) CHECK(error.message == "");
    CHECK(game.log() ==
          "vec3(0, 2, 0)\nfloor\nball\ntop\ntrue\nfloor vec3(0, 1, 0)\nfloor true true\n");
}

TEST_CASE("joints hold, turn, slide, and stop at their limits") {
    Game game(R"({"entities": {
        "post": {"transform": {"position": [0, 5, 0]}, "collider": {"size": [0.2, 0.2, 0.2]},
                 "script": {"source": "joints.lua"}},
        "arm": {"parent": "post", "transform": {"position": [1, 0, 0]},
                "collider": {"size": [2, 0.1, 0.1]}, "rigid_body": {},
                "joint": {"anchor": [-1, 0, 0], "axis": [0, 0, 1], "min": -30, "max": 10}},
        "tip": {"parent": "arm", "transform": {"position": [1, 0, 0]},
                "collider": {"size": [0.1, 0.1, 0.1]}, "rigid_body": {},
                "joint": {"type": "fixed"}},
        "lift": {"transform": {"position": [10, 0, 0]}, "collider": {}, "rigid_body": {},
                 "joint": {"type": "slide", "motor": "position", "target": 2, "speed": 1}},
        "wheel": {"transform": {"position": [20, 0, 0]}, "collider": {}, "rigid_body": {},
                  "joint": {"axis": [1, 0, 0], "motor": "speed", "target": 90}},
        "bob": {"transform": {"position": [30, 0, 0]}, "collider": {}, "rigid_body": {},
                "joint": {"type": "ball", "anchor": [1, 0, 0]}},
        "hook": {"transform": {"position": [40, 5, 0]}, "collider": {}},
        "weight": {"transform": {"position": [41, 5, 0]}, "collider": {}, "rigid_body": {},
                   "joint": {"type": "rope", "to": "hook", "length": 3}}
    }})",
              {{"joints.lua", R"(
        local function at(name) return world.find(name).world_position end
        local function state(name) return world.find(name):joint_state() end
        local function near(a, b, slack) return math.abs(a - b) < (slack or 0.02) end
        function update()
            if time.tick == 60 then
                log("rising", near(state("lift").position, 1, 0.05), near(state("lift").speed, 1))
            elseif time.tick == 300 then
                log("arm", near(state("arm").position, -30, 1), near(at("arm").y, 5 - math.sin(math.rad(30)), 0.03))
                local straight = at("arm") + (at("arm") - at("post"))
                log("tip", (at("tip") - straight):length() < 0.03)
                log("lift", near(state("lift").position, 2), near(at("lift").y, 2), near(at("lift").x, 10))
                log("wheel", near(state("wheel").speed, 90, 1), near(at("wheel").x, 20), near(at("wheel").y, 0))
                log("bob", near((at("bob") - vec3(31, 0, 0)):length(), 1))
                log("weight", (at("weight") - at("hook")):length() < 3.03, at("weight").y < 3)
                -- Changes that make a joint again must not move its zero.
                world.find("lift").rigid_body.mass = 2
                world.find("lift").joint.target = -1
                world.find("arm").joint.max = 20
                world.find("arm").joint.motor = "position"
                world.find("arm").joint.target = 15
                world.find("bob"):remove("joint")
            elseif time.tick == 600 then
                log("later", near(at("lift").y, -1), near(state("arm").position, 15, 1))
                log("free", at("bob").y < -20, state("bob"), state("post"))
                world.find("hook"):destroy()
            elseif time.tick == 660 then
                log("cut", at("weight").y < -2, world.find("weight"):joint_state())
            end
        end)"}});
    game.run(700);
    for (const kiln::Error& error : game.errors) CHECK(error.message == "");
    CHECK(game.log() ==
          "rising true true\narm true true\ntip true\nlift true true true\nwheel true true "
          "true\nbob true\n"
          "weight true true\nlater true true\nfree true nil nil\ncut true nil\n");
}

TEST_CASE("motors in a row hold still") {
    // An arm of six links that turn around other axes in turn, like those of industrial robots.
    std::string scene = R"({"entities": {
        "base": {"transform": {"position": [0, 1, 0]}, "collider": {"size": [0.2, 0.2, 0.2]},
                 "script": {"source": "arm.lua"}})";
    const char* axes[] = {"[0, 1, 0]", "[0, 0, 1]", "[0, 0, 1]",
                          "[0, 0, 1]", "[0, 1, 0]", "[0, 0, 1]"};
    const char* masses[] = {"7", "13", "4", "2", "2", "0.6"};
    const char* strengths[] = {"330", "330", "150", "54", "54", "54"};
    for (int i = 0; i < 6; ++i) {
        const std::string name = "link_" + std::to_string(i + 1);
        const std::string parent = i == 0 ? "base" : "link_" + std::to_string(i);
        scene +=
            ",\n\"" + name + R"(": {"parent": ")" + parent +
            R"(", "transform": {"position": [0.4, 0, 0]}, "collider": {"size": [0.4, 0.1, 0.1]},
                 "rigid_body": {"mass": )" +
            masses[i] + R"(}, "joint": {"anchor": [-0.2, 0, 0], "axis": )" + axes[i] +
            R"(, "motor": "position", "speed": 120, "strength": )" + strengths[i] + "}}";
    }
    scene += "}}";
    Game game(scene, {{"arm.lua", R"(
        local targets = {30, 60, -90, 45, 20, -30}
        local worst = 0
        function update()
            for i, target in ipairs(targets) do
                local link = world.find("link_" .. i)
                link.joint.target = target
                if time.tick > 400 then worst = math.max(worst, math.abs(link:joint_state().position - target)) end
            end
            if time.tick == 600 then log(worst < 1) end
        end)"}});
    game.run(601);
    for (const kiln::Error& error : game.errors) CHECK(error.message == "");
    CHECK(game.log() == "true\n");
}

// A car on a large floor. The script says what the driver does.
std::string car_scene(const std::string& more_setup = "") {
    const auto wheel = [](const std::string& x, const std::string& z, bool front) {
        return R"({"parent": "car", "transform": {"position": [)" + x + ", -0.3, " + z +
               R"(]}, "wheel": {"radius": 0.35, "driven": true, )" +
               (front ? R"("max_steer": 35)" : R"("handbrake_torque": 4000)") + "}}";
    };
    return R"({"entities": {
        "floor": {"transform": {"position": [0, -0.5, 0], "scale": [2000, 1, 2000]},
                  "collider": {"friction": 1}},
        "car": {"transform": {"position": [0, 1, 0]}, "script": {"source": "car.lua"},
                "collider": {"size": [1.8, 0.6, 4]},
                "rigid_body": {"mass": 1200, "center_of_mass": [0, -0.3, 0]},
                "vehicle": {)" +
           more_setup + R"(}},
        "fl": )" +
           wheel("-0.8", "-1.3", true) + R"(, "fr": )" + wheel("0.8", "-1.3", true) +
           R"(, "rl": )" + wheel("-0.8", "1.3", false) + R"(, "rr": )" +
           wheel("0.8", "1.3", false) + "}}";
}

TEST_CASE("a vehicle drives, steers, brakes, and reverses") {
    Game game(car_scene(), {{"car.lua", R"(
        function update()
            local car, state, t = entity.vehicle, entity:vehicle_state(), time.tick
            if t == 60 then
                assert(state.gear == 0 or state.gear == 1)
                for _, wheel in ipairs(state.wheels) do assert(wheel.ground.name == "floor") end
                assert(#state.wheels == 4 and math.abs(state.speed) < 0.1)
                car.throttle = 1
            elseif t == 300 then
                log("fast", state.speed > 15 and state.speed < 60, state.gear > 1, state.rpm > 1000)
                log("ahead", entity.transform.position.z < -30,
                    math.abs(entity.transform.position.x) < 1)
                before = entity:forward()
                car.throttle, car.steer = 0.2, 0.3
            elseif t == 360 then
                log("right", entity:forward().x > before.x + 0.1)
                car.steer, car.throttle = 0, -1
            elseif t == 900 then
                log("reverse", state.speed < -3, state.gear)
                car.throttle, car.brake = 0, 1
            elseif t == 1200 then
                log("stopped", math.abs(state.speed) < 0.1, entity:up().y > 0.99)
            end
        end)"}});
    game.run(1201);
    for (const kiln::Error& error : game.errors) CHECK(error.message == "");
    CHECK(game.log() ==
          "fast true true true\nahead true true\nright true\nreverse true -1\nstopped true true\n");
}

TEST_CASE("wheels follow the ground and turn, and survive changes to the car") {
    Game game(car_scene(), {{"car.lua", R"(
        function update()
            local wheel = world.find("fl")
            if time.tick == 60 then
                rest = wheel.transform.position.y
                log("rest", math.abs(wheel.world_position.y - 0.35) < 0.03)
                entity.vehicle.steer = 1
            elseif time.tick == 70 then
                log("steered", math.abs(wheel.transform.rotation.y) > 5)
                entity.vehicle.steer = 0
                entity.vehicle.engine_torque = 800
                wheel.wheel.grip = 0.5
            elseif time.tick == 130 then
                log("same", math.abs(wheel.transform.position.y - rest) < 0.01)
                wheel:destroy()
            elseif time.tick == 132 then
                log("wheels", #entity:vehicle_state().wheels)
                entity:remove("vehicle")
            elseif time.tick == 134 then
                log("none", entity:vehicle_state())
            end
        end)"}});
    game.run(140);
    for (const kiln::Error& error : game.errors) CHECK(error.message == "");
    CHECK(game.log() == "rest true\nsteered true\nsame true\nwheels 3\nnone nil\n");
}

TEST_CASE("every copy of a mesh has a collider, turned and sized like the copy") {
    Game game(
        R"({"entities": {
        "posts": {"transform": {"position": [0, 0, -5]},
                  "mesh": {"source": "cube", "copies": "posts.copies.json"},
                  "collider": {"size": [1, 1, 1]}},
        "a": {"script": {"source": "a.lua"}}}})",
        {{"posts.copies.json", R"({"copies": [[0, 0, 0], [10, 0, 0, 45], [20, 0, 0, 0, 4]]})"},
         {"a.lua", R"(
        function update()
            for x = 0, 25, 5 do
                local hit = physics.raycast(vec3(x, 0, 5), vec3(0, 0, -1), 50)
                log(x .. " " .. (hit and string.format("%.2f", hit.distance) or "nothing"))
            end
        end)"}});
    game.run(2);
    for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
    const std::string log = game.log();
    CAPTURE(log);
    CHECK(log.find("0 9.50") != std::string::npos);
    CHECK(log.find("5 nothing") != std::string::npos);
    CHECK(log.find("10 9.29") != std::string::npos);
    CHECK(log.find("20 8.00") != std::string::npos);
}

TEST_CASE("particles appear, fall, fade, and end") {
    Game game(R"({"entities": {
        "a": {"transform": {"position": [0, 10, 0], "rotation": [90, 0, 0]},
              "script": {"source": "a.lua"},
              "particles": {"emitting": false, "life": 0.5, "speed": 2, "spread": 0,
                            "gravity": 1, "size": 1, "end_size": 3, "opacity": 0.8}}}})",
              {{"a.lua", R"(
        function start() entity:emit(20) end)"}});
    game.run(2);
    CHECK(game.errors.empty());
    const auto sprites = [&]() -> std::vector<kiln::Sprite> {
        const auto& batches = game.simulation->world().sprites();
        return batches.empty() ? std::vector<kiln::Sprite>() : batches[0].sprites;
    };
    REQUIRE(sprites().size() == 20);
    // Straight up at first.
    CHECK(sprites()[0].position.y > 10.0f);
    CHECK(sprites()[0].position.x == doctest::Approx(0.0f));
    const float young = sprites()[0].size;
    game.run(18);
    REQUIRE(sprites().size() == 20);
    CHECK(sprites()[0].size > young);
    CHECK(sprites()[0].opacity < 0.8f);
    game.run(20);
    CHECK(sprites().empty());
}

TEST_CASE("particles keep coming at their rate, and stay behind when their entity is gone") {
    Game game(R"({"entities": {
        "a": {"transform": {}, "script": {"source": "a.lua"},
              "particles": {"rate": 90, "life": 5, "speed": 0}}}})",
              {{"a.lua", R"(
        local age = 0
        function update()
            age = age + 1
            entity.transform.position = vec3(age, 0, 0)
            if age == 20 then entity:destroy() end
        end)"}});
    game.run(19);
    REQUIRE(game.simulation->world().sprites().size() == 1);
    // One and a half per tick, spread evenly over the way.
    const std::vector<kiln::Sprite>& sprites = game.simulation->world().sprites()[0].sprites;
    REQUIRE(sprites.size() == 28);
    for (size_t i = 3; i < sprites.size(); ++i) {
        const float step = sprites[i].position.x - sprites[i - 1].position.x;
        CHECK(step >= 0.49f);
        CHECK(step <= 1.01f);
    }
    game.run(10);
    REQUIRE(game.simulation->world().sprites().size() == 1);
    CHECK(game.simulation->world().sprites()[0].sprites.size() >= 28);
    CHECK(game.errors.empty());
}

TEST_CASE("emit needs particles") {
    CHECK(error_of("function update() entity:emit(3) end").find("particles") != std::string::npos);
}

TEST_CASE("things stand on a terrain where it is drawn") {
    // One bright pixel in the middle of 5 by 5 makes a pyramid, 10 meters high and 20 wide.
    kiln::Image image{5, 5, nvrhi::Format::SRGBA8_UNORM, std::vector<std::byte>(100)};
    for (size_t i = 0; i < 4; ++i) image.pixels[12 * 4 + i] = std::byte{255};
    const TempFolder folder;
    REQUIRE_FALSE(kiln::write_image(folder.path / "a.png", image));
    Game game(R"({"entities": {
        "hill": {"transform": {"position": [100, 2, 0]},
                 "mesh": {"source": "hill.terrain.json"}, "collider": {"shape": "mesh"}},
        "a": {"script": {"source": "a.lua"}}}})",
              {{"heights.png", kiln::read_file(folder.path / "a.png").value()},
               {"hill.terrain.json", R"({"heights": "heights.png", "size": [40, 10, 40]})"},
               {"a.lua", R"(
        function update()
            for x = 80, 125, 5 do
                local hit = physics.raycast(vec3(x, 50, 0), vec3(0, -1, 0), 100)
                log(x .. " " .. (hit and string.format("%.1f", hit.point.y) or "nothing"))
            end
        end)"}});
    game.run(1);
    for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
    const std::string log = game.log();
    CAPTURE(log);
    for (const char* line : {"90 2.0", "95 7.0", "100 12.0", "105 7.0", "110 2.0", "125 nothing"}) {
        CAPTURE(line);
        CHECK(log.find(line) != std::string::npos);
    }
}

TEST_CASE("a script can end the game") {
    Game game(kOneScript,
              {{"a.lua", "function update() if time.tick == 3 then world.quit() end end"}});
    game.run(3);
    CHECK_FALSE(game.simulation->scripts().quit());
    game.run(1);
    CHECK(game.simulation->scripts().quit());
}

TEST_CASE("scripts can save values for the next run") {
    Game game(kOneScript, {{"a.lua", R"(
        function update()
            if time.tick == 0 then
                log(saved.get("best"), saved.get("nothing"))
                saved.set("runs", {1, 2})
                saved.set("best", nil)
            end
        end)"}});
    game.simulation->scripts().set_saved({{"best", 12.5}});
    game.run(1);
    CHECK(game.errors.empty());
    CHECK(game.log().find("12.5") != std::string::npos);
    const auto saved = game.simulation->scripts().take_saved();
    REQUIRE(saved);
    CHECK(*saved == kiln::Json{{"runs", {1, 2}}});
    game.run(1);
    CHECK_FALSE(game.simulation->scripts().take_saved());
}

TEST_CASE("scripts hear about UI elements, and give new entities a parent") {
    Game game(R"({"entities": {
        "menu": {"ui": {"stack": "column"}, "script": {"source": "a.lua"}},
        "name": {"parent": "menu", "ui": {}, "text": {}, "text_input": {}},
        "music": {"parent": "menu", "ui": {}, "toggle": {}}}})",
              {{"a.lua", R"(
        function start()
            log(world.spawn("x", {parent = "menu", ui = {}}).parent.name)
            log(world.spawn("y", {parent = entity, ui = {}}).parent.name)
            log(pcall(world.spawn, "z", {parent = "mneu", ui = {}}))
            log(world.find("z"))
        end
        function on_select(e) log("select " .. e.name) end
        function on_change(e) log("change " .. e.name .. " " .. e.text.value) end
        function on_submit(e) log("submit " .. e.text.value) end
        function update() if input.typing() then log("typing") end end)"}});
    game.run(1);
    const std::string started = game.log();
    CHECK(started.starts_with("menu\nmenu\nfalse"));
    CHECK(started.find("there is no parent \"mneu\"") != std::string::npos);
    CHECK(started.ends_with("nil\n"));
    game.simulation->input().click("name");
    game.simulation->input().type("hi");
    game.run(1);
    CHECK(game.log() == "select name\nchange name hi\n");
    game.simulation->input().press("enter");
    game.run(1);
    CHECK(game.log() == "typing\nsubmit hi\n");
    game.run(1);
    CHECK(game.log().empty());
    for (const kiln::Error& error : game.errors) CHECK(error.message == "");
}

TEST_CASE("colliders that are parts make one body") {
    // A dumbbell: without its parts, the bar in the middle would fall onto the floor.
    Game game(R"({"entities": {
        "floor": {"transform": {"position": [0, -0.5, 0]}, "collider": {"size": [20, 1, 20]}},
        "bar": {"transform": {"position": [0, 1, 0]}, "collider": {"size": [2, 0.1, 0.1]},
                "rigid_body": {}},
        "left": {"parent": "bar", "transform": {"position": [-1, 0, 0]},
                 "collider": {"shape": "sphere", "radius": 0.4, "part": true}},
        "holder": {"parent": "bar", "transform": {"position": [1, 0, 0]}},
        "right": {"parent": "holder", "transform": {"scale": [2, 2, 2]},
                  "collider": {"shape": "sphere", "radius": 0.2, "part": true}}
    }})",
              {});
    game.run(120);
    REQUIRE(game.errors.empty());
    CHECK(game.position("bar").y == doctest::Approx(0.4f).epsilon(0.05));
    CHECK(game.position("left").x == -1.0f);
    // What is hit is the body, and it can be left out as a whole.
    kiln::World& world = game.simulation->world();
    const auto hit = game.simulation->physics().raycast({1, 5, 0}, {0, -1, 0}, 10.0f);
    REQUIRE(hit.has_value());
    CHECK(hit->entity == world.find("bar"));
    const auto below =
        game.simulation->physics().raycast({1, 5, 0}, {0, -1, 0}, 10.0f, world.find("bar"));
    REQUIRE(below.has_value());
    CHECK(below->entity == world.find("floor"));

    // A part that goes away is missing in the body too.
    world.destroy(world.find("right"));
    game.run(120);
    CHECK(world.world_matrix(world.find("holder"))[3].y < 0.2f);
}

TEST_CASE("a body can consist of parts only") {
    Game game(R"({"entities": {
        "floor": {"transform": {"position": [0, -0.5, 0]}, "collider": {"size": [20, 1, 20]}},
        "table": {"transform": {"position": [0, 1, 0]}, "rigid_body": {}},
        "top": {"parent": "table", "transform": {"position": [0, 0.5, 0]},
                "collider": {"size": [1, 0.1, 1], "part": true}},
        "leg": {"parent": "table", "transform": {"position": [0, 0, 0]},
                "collider": {"shape": "cylinder", "radius": 0.3, "height": 0.9, "part": true}}
    }})",
              {});
    game.run(120);
    CHECK(game.errors.empty());
    CHECK(game.position("table").y == doctest::Approx(0.45f).epsilon(0.05));
}

TEST_CASE("cylinders stand on their flat side and roll on the round one") {
    Game game(R"({"entities": {
        "floor": {"transform": {"position": [0, -0.5, 0]}, "collider": {"size": [40, 1, 40]}},
        "standing": {"transform": {"position": [0, 0.5, 3]},
                     "collider": {"shape": "cylinder", "radius": 0.3, "height": 1}, "rigid_body": {}},
        "lying": {"transform": {"position": [0, 0.3, 0], "rotation": [0, 0, 90]},
                  "collider": {"shape": "cylinder", "radius": 0.3, "height": 1}, "rigid_body": {}}
    }})",
              {});
    kiln::World& world = game.simulation->world();
    game.simulation->physics().set_velocity(world.find("standing"), {0, 0, -1});
    game.simulation->physics().set_velocity(world.find("lying"), {0, 0, -1});
    game.run(120);
    CHECK(game.position("standing").y == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(game.position("standing").z > 2.5f);
    CHECK(game.position("lying").z < -1.0f);
}

TEST_CASE("a joint can start away from zero") {
    // The limits, the target, and the reported place all count from the same zero.
    Game game(R"({"entities": {
        "arm": {"transform": {"rotation": [0, 60, 0]}, "collider": {"size": [0.1, 0.1, 1]},
                "rigid_body": {"gravity": 0},
                "joint": {"min": 40, "max": 100, "start": 60, "motor": "position", "target": 60}}
    }})",
              {});
    const kiln::Entity arm = game.simulation->world().find("arm");
    const auto place = [&] { return game.simulation->physics().joint(arm)->position; };
    game.run(30);
    REQUIRE(game.errors.empty());
    CHECK(place() == doctest::Approx(60.0f).epsilon(0.01));
    game.simulation->world().get<kiln::Joint>(arm)->target = 90.0f;
    game.run(120);
    CHECK(place() == doctest::Approx(90.0f).epsilon(0.01));
    CHECK(game.simulation->world().get<kiln::Transform>(arm)->rotation.y ==
          doctest::Approx(90.0f).epsilon(0.01));
    game.simulation->world().get<kiln::Joint>(arm)->target = 0.0f;
    game.run(120);
    CHECK(place() == doctest::Approx(40.0f).epsilon(0.02));
}

TEST_CASE("wind makes waves as high as on a real sea") {
    kiln::Water water;
    water.wind = 10.0f;
    water.fetch = 1e6f;
    // Four times the usual height is what sailors call the height of the waves. Tables say 2.1 to
    // 2.5 meters.
    const kiln::WaveSet sea = kiln::make_waves(water);
    CHECK(4.0f * sea.typical_height > 1.8f);
    CHECK(4.0f * sea.typical_height < 2.8f);
    // Slopes from photos of the glitter of the sun: 0.003 + 0.00512 * wind.
    float slopes = 0.0f;
    const kiln::WaveCell* cell = sea.cells.data();
    for (const float tile : sea.tiles) {
        for (int z = -kiln::kMostRepeats; z <= kiln::kMostRepeats; ++z) {
            for (int x = -kiln::kMostRepeats; x <= kiln::kMostRepeats; ++x, ++cell) {
                const float steepness = glm::length(cell->height) * glm::two_pi<float>() *
                                        glm::length(glm::vec2(x, z)) / tile;
                slopes += 0.5f * steepness * steepness;
            }
        }
    }
    CHECK(slopes == doctest::Approx(0.054).epsilon(0.3));
    water.fetch = 100.0f;
    CHECK(4.0f * kiln::make_waves(water).typical_height < 0.3f);
    // The normal fits the height next to it.
    const auto height = [&](float x, float z) {
        return kiln::waves_at(water, sea, {x, z}, 2.0).height;
    };
    const glm::vec3 normal = kiln::waves_at(water, sea, {3, 4}, 2.0).normal;
    CHECK(-normal.x / normal.y ==
          doctest::Approx((height(3.01f, 4) - height(2.99f, 4)) / 0.02f).epsilon(0.05));
    CHECK(-normal.z / normal.y ==
          doctest::Approx((height(3, 4.01f) - height(3, 3.99f)) / 0.02f).epsilon(0.05));
}

TEST_CASE("scripts and boats know the waves that matter") {
    for (const auto& [wind, fetch] : {std::pair{20.0f, 3e5f}, {17.0f, 4e4f}, {6.0f, 200.0f}}) {
        CAPTURE(wind);
        kiln::Water water;
        water.wind = wind;
        water.fetch = fetch;
        const kiln::WaveSet set = kiln::make_waves(water);
        size_t count = 0;
        double all = 0.0;
        for (const kiln::WaveCell& cell : set.cells) {
            if (cell.height != glm::vec2(0.0f)) ++count;
            all += static_cast<double>(glm::dot(cell.height, cell.height));
        }
        CHECK(count > 5000);
        double known = 0.0;
        for (const kiln::Wave& wave : set.large) {
            known += static_cast<double>(wave.height) * static_cast<double>(wave.height);
        }
        CHECK(set.large.size() < 150);
        // Heights are square roots of this, so the rest moves the surface by a tenth of the usual.
        CHECK(known > 0.98 * all);
        // They start again without a jump.
        const auto height = [&](double time) {
            return kiln::waves_at(water, set, {3, 4}, time).height;
        };
        CHECK(height(kiln::kWavePeriod + 1.5) == doctest::Approx(height(1.5)).epsilon(1e-4));
        CHECK(std::abs(height(kiln::kWavePeriod + 1e-4) - height(kiln::kWavePeriod - 1e-4)) <
              0.01f * set.typical_height);
    }
}

TEST_CASE("light things float, and scripts know how high the water is") {
    Game game(R"({"entities": {
        "lake": {"transform": {"position": [0, 2, 0]}, "water": {"wind": 0}},
        "wood": {"transform": {"position": [0, 3, 0]}, "collider": {}, "rigid_body": {"mass": 600}},
        "iron": {"transform": {"position": [5, 3, 0]}, "collider": {}, "rigid_body": {"mass": 7000}},
        "stone": {"transform": {"position": [-5, 3, 0]}, "collider": {}, "rigid_body": {"mass": 600, "buoyancy": 0}},
        "dry": {"transform": {"position": [200, 3, 0]}, "collider": {}, "rigid_body": {"mass": 600}},
        "a": {"script": {"source": "a.lua"}}}})",
              {{"a.lua", R"(
        function start()
            log(string.format("%.2f", water.height(vec3(1, 9, 1))), water.height(vec3(99, 0, 0)))
            log(water.normal(vec3(1, 9, 1)).y)
        end)"}});
    game.run(600);
    CHECK(game.errors.empty());
    CHECK(game.log() == "2.00 nil\n1.0\n");
    // Six tenths of it are under water.
    CHECK(game.position("wood").y == doctest::Approx(1.9).epsilon(0.02));
    CHECK(game.position("iron").y < -5.0f);
    CHECK(game.position("stone").y < -5.0f);
    CHECK(game.position("dry").y < -5.0f);
}
