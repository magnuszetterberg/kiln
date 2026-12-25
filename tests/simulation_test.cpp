#include "kiln/sim/simulation.h"

#include <doctest/doctest.h>

#include <map>

#include "kiln/core/text.h"
#include "kiln/scene/project.h"
#include "temp_folder.h"

namespace {

// Runs a scene whose scripts are given as text.
struct Game {
    Game(const std::string& scene, const std::map<std::string, std::string>& scripts,
         uint32_t seed = 1) {
        for (const auto& [name, text] : scripts) {
            REQUIRE_FALSE(kiln::write_file(folder.path / name, text).has_value());
        }
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", scene).has_value());
        kiln::Errors problems;
        auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", problems);
        for (const kiln::Error& error : problems) FAIL(error.message);
        simulation = std::make_unique<kiln::Simulation>(std::move(world), folder.path,
                                                        kiln::ProjectSettings{}, seed);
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
