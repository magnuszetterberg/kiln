#include "kiln/runtime/session.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <sstream>
#include <thread>

#include "kiln/core/text.h"
#include "kiln/render/scene_queries.h"
#include "temp_folder.h"

namespace fs = std::filesystem;

namespace {

// A running game whose files can be changed.
struct Game {
    void write(const std::string& path, const std::string& text) {
        REQUIRE_FALSE(kiln::write_file(root / path, text));
        // File times can be too coarse to tell two quick writes apart.
        ++writes;
        fs::last_write_time(root / path,
                            fs::file_time_type::clock::now() + std::chrono::seconds(writes));
    }

    void start(const std::string& scene) {
        write("main.scene.json", scene);
        settings.main_scene = "main.scene.json";
        kiln::Errors errors;
        auto world = kiln::load_scene(root, root / settings.main_scene, errors);
        REQUIRE(errors.empty());
        simulation = std::make_unique<kiln::Simulation>(std::move(world), root, settings, 1,
                                                        settings.main_scene);
        auto opened = kiln::Session::open(root, settings, "", *simulation);
        REQUIRE_MESSAGE(opened.ok(), opened.error().message);
        session = std::move(opened.value());
    }

    // The answer to the last of these commands.
    kiln::Json send(const std::string& commands) {
        std::istringstream lines(session->answer(commands));
        std::string last;
        for (std::string line; std::getline(lines, line);) last = line;
        return kiln::Json::parse(last);
    }

    TempFolder folder;
    fs::path root = folder.path;
    int writes = 0;
    kiln::ProjectSettings settings;
    std::unique_ptr<kiln::Simulation> simulation;
    std::unique_ptr<kiln::Session> session;
};

kiln::Json numbers(float x, float y, float z) {
    return kiln::ValueTraits<glm::vec3>::write({x, y, z});
}

}  // namespace

TEST_CASE_FIXTURE(Game, "commands step, press keys, and look inside") {
    write("a.lua",
          "function update() if input.pressed('d') then count = (count or 0) + 1 log(count) end\n"
          "entity.transform.position = vec3(time.tick, 0, 0) end function get() return count end");
    start(R"({"entities": {"a": {"transform": {}, "script": {"source": "a.lua"}}}})");

    CHECK(send("step 5")["tick"] == 5);
    CHECK(send("show a transform")["result"]["position"] == numbers(4, 0, 0));
    CHECK(send("show a transform")["result"]["scale"] == numbers(1, 1, 1));
    CHECK(send("tap d\nstep 3")["log"] == kiln::Json({"1"}));
    CHECK(send("tap d\nstep")["log"] == kiln::Json({"2"}));
    CHECK(send("press d\nstep 2\nrelease d\nstep\npress d\nstep 4")["log"] == kiln::Json({"4"}));

    CHECK(send("lua 1 + 2")["result"] == 3);
    CHECK(send("lua world.find('a')")["result"] == "a");
    CHECK(send("lua x = 5\nlua x * 2")["result"] == 10);
    CHECK(send("until time.tick > 30")["result"] == true);
    CHECK(send("list")["result"]["a"] == kiln::Json({"transform", "script"}));
    CHECK(send("reset")["tick"] == 0);
    CHECK(send("step\nshow a")["result"]["script"]["source"] == "a.lua");

    SUBCASE("mistakes") {
        const kiln::Json typo = send("stp\nstep 100");
        CHECK(typo["ok"] == false);
        CHECK(typo["errors"][0].get<std::string>().find("\"step\"") != std::string::npos);
        CHECK(typo["tick"] == 1);  // the rest is left out
        CHECK(send("press nokey")["ok"] == false);
        CHECK(send("step many")["ok"] == false);
        CHECK(send("show b")["ok"] == false);
        CHECK(send("show a light")["ok"] == false);
        CHECK(send("lua nothing.x")["ok"] == false);
        CHECK(send("lua 1 +")["ok"] == false);
        CHECK(send("until false")["ok"] == false);
        CHECK(send("lua 1")["ok"] == true);
    }
    SUBCASE("the end") {
        CHECK_FALSE(session->quit());
        send("quit");
        CHECK(session->quit());
    }
}

TEST_CASE_FIXTURE(Game, "a changed script keeps what it knows") {
    write("a.lua", "function start() n = 10 end function update() n = n + 1 end");
    start(R"({"entities": {"a": {"script": {"source": "a.lua"}}}})");
    send("step 5");
    write("a.lua", "function start() n = 0 end function update() n = n + 100 log(n) end");
    CHECK(send("step")["log"] == kiln::Json({"reloaded a.lua", "115"}));

    // A mistake leaves the old version running.
    write("a.lua", "function update(");
    const kiln::Json broken = send("step");
    CHECK(broken["ok"] == true);
    CHECK(broken["log"][0].get<std::string>().starts_with("a.lua:1: error:"));
    CHECK(broken["log"][1] == "215");

    // A script that has failed works again once it is corrected.
    write("a.lua", "function update() nope() end");
    CHECK(send("step")["ok"] == false);
    write("a.lua", "function update() log(n) end");
    CHECK(send("step")["log"] == kiln::Json({"reloaded a.lua", "215"}));
}

TEST_CASE_FIXTURE(Game, "a mistake pauses the game until the file changes") {
    write("a.lua", "function update() nope() end");
    start(R"({"entities": {"a": {"script": {"source": "a.lua"}}}})");
    kiln::Errors errors;
    simulation->step(errors);
    REQUIRE_FALSE(errors.empty());
    session->stop_for(errors);
    CHECK(errors.empty());
    CHECK(session->paused());
    session->reload();
    CHECK(session->paused());
    write("a.lua", "function update() end");
    session->reload();
    CHECK_FALSE(session->paused());

    // A pause that was asked for stays.
    send("pause");
    write("a.lua", "function update() log('hi') end");
    session->reload();
    CHECK(session->paused());
}

TEST_CASE_FIXTURE(Game, "a changed scene only changes what is different in the file") {
    write("lamp.prefab.json",
          R"({"entities": {"lamp": {"transform": {}, "light": {"intensity": 1}}}})");
    start(R"({"entities": {
        "a": {"transform": {"position": [1, 0, 0]}, "light": {"intensity": 2}},
        "b": {"transform": {}},
        "lamp_1": {"prefab": "lamp.prefab.json", "transform": {"position": [5, 0, 0]}}}})");
    send("lua world.find('a').transform.position = vec3(9, 9, 9)");
    write("main.scene.json", R"({"entities": {
        "a": {"transform": {"position": [1, 0, 0], "scale": [2, 2, 2]}},
        "c": {"parent": "a", "transform": {}, "light": {"color": [1, 0, 0]}},
        "lamp_1": {"prefab": "lamp.prefab.json", "transform": {"position": [5, 0, 0]}}}})");
    CHECK(send("list")["log"] == kiln::Json({"reloaded main.scene.json"}));

    const kiln::Json a = send("show a")["result"];
    CHECK(a["transform"]["position"] == numbers(9, 9, 9));
    CHECK(a["transform"]["scale"] == numbers(2, 2, 2));
    CHECK_FALSE(a.contains("light"));
    CHECK(send("show c")["result"]["parent"] == "a");
    CHECK(send("show b")["ok"] == false);

    write("lamp.prefab.json",
          R"({"entities": {"lamp": {"transform": {}, "light": {"intensity": 7}}}})");
    CHECK(send("show lamp_1 light")["result"]["intensity"] == 7);
    CHECK(send("show lamp_1 transform")["result"]["position"] == numbers(5, 0, 0));

    write("main.scene.json", "{");
    CHECK(send("show c")["ok"] == true);
    CHECK(send("step")["ok"] == true);
}

TEST_CASE_FIXTURE(Game, "questions about the picture need no picture") {
    settings.width = 200;
    settings.height = 100;
    start(R"({"entities": {
        "camera": {"transform": {"position": [0, 0, 5]}, "camera": {"fov": 90}},
        "near": {"transform": {"position": [0, 0, 1]}, "mesh": {"source": "cube"}},
        "far": {"transform": {"position": [0, 0, -5], "scale": [4, 4, 1]}, "mesh": {"source": "cube"}},
        "behind": {"transform": {"position": [0, 0, 9]}, "mesh": {"source": "cube"}},
        "floor": {"transform": {"position": [0, -2, 0], "scale": [50, 1, 50]}, "mesh": {"source": "plane"}}}})");
    const kiln::Json visible = send("visible")["result"];
    CHECK(visible.size() == 3);
    CHECK(visible.begin().key() == "near");
    // The front is 3.5 meters away, where the picture is 7 meters high.
    CHECK(visible["near"]["bounds"] == kiln::Json({93, 43, 14, 14}));
    CHECK(visible["near"]["distance"] == 4);
    // It reaches below the camera, so it fills the lower part from side to side.
    CHECK(visible["floor"]["bounds"][0] == 0);
    CHECK(visible["floor"]["bounds"][2] == 200);
    CHECK_FALSE(visible.contains("behind"));

    const kiln::Json center = send("pick 100 50")["result"];
    CHECK(center["entity"] == "near");
    CHECK(center["point"][2].get<float>() == doctest::Approx(1.5f));
    CHECK(send("pick 109 45")["result"]["entity"] == "far");
    CHECK(send("pick 100 95")["result"]["entity"] == "floor");
    CHECK(send("pick 100 2")["result"] == "nothing");
}

TEST_CASE_FIXTURE(Game, "questions about the picture count from the corner of the window") {
    settings.width = 200;
    settings.height = 200;
    settings.picture_aspect = 2.0f;  // 50 rows of black above and below
    start(R"({"entities": {
        "camera": {"transform": {"position": [0, 0, 5]}, "camera": {"fov": 90}},
        "near": {"transform": {"position": [0, 0, 1]}, "mesh": {"source": "cube"}}}})");
    CHECK(send("visible")["result"]["near"]["bounds"] == kiln::Json({93, 93, 14, 14}));
    CHECK(send("pick 100 100")["result"]["entity"] == "near");
    CHECK(send("pick 100 50")["result"] == "nothing");
}

TEST_CASE_FIXTURE(Game, "other programs can ask, and only one game listens for a project") {
    start(R"({"entities": {"a": {"transform": {}}}})");
    kiln::Session& running = *session;
    CHECK_FALSE(kiln::Session::open(root, settings, "", *simulation).ok());
    CHECK_FALSE(kiln::ask_local_server(kiln::session_address(root / "other"), "step").ok());

    std::atomic<bool> done = false;
    kiln::Result<std::string> reply = std::string();
    std::thread asking([&] {
        reply = kiln::ask_local_server(kiln::session_address(root), "step 3\nlist");
        done = true;
    });
    while (!done) running.serve(std::chrono::milliseconds(20));
    asking.join();
    REQUIRE_MESSAGE(reply.ok(), reply.error().message);
    CHECK(reply.value().starts_with("{\"ok\":true,\"tick\":3}\n"));

    // The address is free again afterwards.
    session.reset();
    CHECK(kiln::Session::open(root, settings, "", *simulation).ok());
}

TEST_CASE("a single command needs no quotes") {
    const auto lines = &kiln::Session::to_lines;
    CHECK(lines({"step", "60"}) == "step 60 ");
    CHECK(lines({"click", "pause"}) == "click pause ");
    CHECK(lines({"pause", "step"}) == "pause\nstep\n");
    CHECK(lines({"step 60", "list"}) == "step 60\nlist\n");
    CHECK(lines({"typo", "list"}) == "typo\nlist\n");
    CHECK(lines({}).empty());
}
