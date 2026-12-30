#include "kiln/cli/cli.h"

#include <doctest/doctest.h>

#include <array>
#include <filesystem>
#include <sstream>

#include "kiln/audio/mixer.h"
#include "kiln/core/json.h"
#include "kiln/core/text.h"
#include "kiln/platform/dynamic_library.h"
#include "kiln/platform/folders.h"
#include "kiln/platform/process.h"
#include "kiln/runtime/capturer.h"
#include "kiln/runtime/film_recorder.h"
#include "kiln/runtime/player.h"
#include "kiln/scene/components.h"
#include "temp_folder.h"

namespace fs = std::filesystem;

namespace {

struct Output {
    int code;
    std::string out;
    std::string err;
};

Output run(std::vector<std::string> arguments, const std::string& input = "") {
    std::istringstream in(input);
    std::ostringstream out;
    std::ostringstream err;
    const int code = kiln::run_cli(arguments, in, out, err);
    return {code, out.str(), err.str()};
}

// A fresh project made by `kiln new`.
struct Project {
    Project() { REQUIRE(run({"new", root.string()}).code == 0); }

    Output kiln(std::vector<std::string> arguments, const std::string& input = "") const {
        arguments.insert(arguments.end(), {"--project", root.string()});
        return run(arguments, input);
    }

    TempFolder folder;
    fs::path root = folder.path / "game";
};

}  // namespace

TEST_CASE("a new project is valid and already formatted") {
    const Project project;
    CHECK(project.kiln({"validate"}).out == "ok\n");
    for (const char* file :
         {"project.json", "scenes/main.scene.json", "materials/clay.material.json"}) {
        const std::string before = kiln::read_file(project.root / file).value();
        CHECK(project.kiln({"format", file}).code == 0);
        CHECK(kiln::read_file(project.root / file).value() == before);
    }
    CHECK(project.kiln({"test"}).out == "1 passed, 0 failed\n");
    CHECK(run({"new", project.root.string()}).code == 1);
}

TEST_CASE("a new project keeps files that are already there") {
    const TempFolder folder;
    REQUIRE(!kiln::write_file(folder.path / "AGENTS.md", "mine\n"));
    CHECK(run({"new", folder.path.string()}).code == 0);
    CHECK(kiln::read_file(folder.path / "AGENTS.md").value() == "mine\n");
}

TEST_CASE("inspect lists entities and prints components with defaults") {
    const Project project;
    CHECK(project.kiln({"inspect"}).out.find("box: transform mesh script\n") != std::string::npos);
    const Output camera = project.kiln({"inspect", "camera", "camera", "--json"});
    CHECK(camera.out ==
          "{\"fov\":60,\"near\":0.1,\"far\":1000,\"exposure\":0,\"bloom\":0.04,"
          "\"f_stop\":0,\"focus\":5,\"shutter\":0,\"sharpness\":0.25}\n");
    const Output typo = project.kiln({"inspect", "bx"});
    CHECK(typo.code == 1);
    CHECK(typo.err.find("did you mean \"box\"?") != std::string::npos);
}

TEST_CASE("scenes can be inspected and formatted without a project, or with a broken one") {
    const Project project;
    for (const char* broken : {R"({"name": "x", "main_scene": "gone.scene.json"})", "{", ""}) {
        if (*broken == '\0') {
            fs::remove(project.root / "project.json");
        } else {
            REQUIRE_FALSE(kiln::write_file(project.root / "project.json", broken).has_value());
        }
        CHECK(project.kiln({"inspect", "scenes/main.scene.json", "box"}).code == 0);
        CHECK(project.kiln({"format", "scenes/main.scene.json"}).code == 0);
    }
}

TEST_CASE("validate reports a missing material as text and as JSON") {
    const Project project;
    fs::remove(project.root / "materials/clay.material.json");
    const Output text = project.kiln({"validate"});
    CHECK(text.code == 1);
    CHECK(text.err.find("main.scene.json:") != std::string::npos);
    const Output json = project.kiln({"validate", "--json"});
    CHECK(json.code == 1);
    const kiln::Json result = kiln::Json::parse(json.out);
    CHECK(result["ok"] == false);
    CHECK(result["errors"][0]["line"].get<int>() > 1);
}

TEST_CASE("format leaves a broken file untouched") {
    const Project project;
    const std::string broken = R"({"metalic": 1})";
    REQUIRE_FALSE(kiln::write_file(project.root / "x.material.json", broken).has_value());
    CHECK(project.kiln({"format", "x.material.json"}).code == 1);
    CHECK(kiln::read_file(project.root / "x.material.json").value() == broken);
}

TEST_CASE("schema covers every component and documents every field") {
    const kiln::Json schema = kiln::Json::parse(run({"schema", "--json"}).out);
    for (const std::string& name : kiln::World().component_names()) {
        REQUIRE(schema["components"].contains(name));
        for (const auto& field : schema["components"][name]["fields"]) {
            CHECK_FALSE(field["doc"].get<std::string>().empty());
        }
    }
    CHECK(schema["commands"].contains("validate"));
}

TEST_CASE("batch runs every line and fails if any line fails") {
    const Project project;
    const Output good = project.kiln({"batch"}, "validate\n\ninspect box transform\n");
    CHECK(good.code == 0);
    CHECK(good.out.starts_with("ok\n{\"position\": [0, 0.5, 0]"));
    const Output bad = project.kiln({"batch"}, "inspekt\nvalidate\n");
    CHECK(bad.code == 1);
    CHECK(bad.out == "ok\n");
    CHECK(bad.err.find("did you mean \"inspect\"?") != std::string::npos);
}

TEST_CASE("sizes and parts of pictures are only read from complete text") {
    uint32_t width = 1;
    uint32_t height = 2;
    CHECK_FALSE(kiln::parse_size("640,0,20,10", width, height));
    CHECK_FALSE(kiln::parse_size("640x", width, height));
    CHECK(width == 1);
    CHECK(height == 2);
    CHECK(kiln::parse_size("640x360", width, height));
    CHECK(width == 640);
    std::array<uint32_t, 4> crop{};
    CHECK_FALSE(kiln::parse_crop("1,2,3,0", crop));
    CHECK_FALSE(kiln::parse_crop("640x360", crop));
    CHECK(crop == std::array<uint32_t, 4>{});
    CHECK(kiln::parse_crop("1,2,3,4", crop));
    CHECK(crop == std::array<uint32_t, 4>{1, 2, 3, 4});
}

TEST_CASE("capture writes an image of the main scene") {
    const Project project;
    const std::string png = (project.root / "shot.png").string();
    const Output good = project.kiln({"capture", png, "--size", "64x32", "--json"});
    CHECK_MESSAGE(good.code == 0, good.out);
    CHECK(kiln::read_file(png).value().starts_with("\x89PNG"));
    CHECK(kiln::Json::parse(good.out)["passes"].contains("gbuffer"));
    CHECK(project.kiln({"capture", png, "--target", "depth"}).err.find(".exr") !=
          std::string::npos);
    CHECK(project.kiln({"capture", png, "--size", "64"}).err.find("WIDTHxHEIGHT") !=
          std::string::npos);
    CHECK(project.kiln({"capture", png, "--size", "64x32", "--crop", "40,8,100,10"}).code == 0);
    // The size is in the file's header, after 16 bytes.
    const std::string part = kiln::read_file(png).value();
    CHECK(part[19] == 24);
    CHECK(part[23] == 10);
    CHECK(project.kiln({"capture", png, "--size", "64x32", "--crop", "64,0,8,8"})
              .err.find("64x32 pixels") != std::string::npos);
    CHECK(project.kiln({"capture", png, "--crop", "1,2,3"}).err.find("X,Y,WIDTH,HEIGHT") !=
          std::string::npos);
    CHECK(project.kiln({"validate", "--size", "1x1"}).code == 1);
}

TEST_CASE("benchmark measures every pass and keeps a baseline") {
    const Project project;
    const std::string baseline = (project.root / "baseline.json").string();
    const std::vector<std::string> command = {"benchmark", "--size",     "64x32", "--frames",
                                              "3",         "--baseline", baseline};
    const Output first = project.kiln(command);
    REQUIRE_MESSAGE(first.code == 0, first.err);
    const kiln::Json result = kiln::Json::parse(first.out);
    CHECK(result["frames"] == 3);
    CHECK(result["passes"]["gbuffer"]["gpu"].contains("median"));
    CHECK(result["cpu"]["p95"] >= result["cpu"]["median"]);
    CHECK(result["cpu"]["slowest"] >= result["cpu"]["p95"]);
    CHECK(result["slowest_by_second"]["gpu"].size() == 1);
    CHECK(kiln::Json::parse(kiln::read_file(baseline).value()) == result);

    const Output wrong = project.kiln({"benchmark", "--size", "32x32", "--frames", "1",
                                       "--baseline", baseline, "--budget", "0.000001"});
    CHECK(wrong.code == 1);
    CHECK(wrong.err.find("the budget is 0.00 ms") != std::string::npos);
    CHECK(wrong.err.find("different size") != std::string::npos);
    CHECK(project.kiln({"benchmark", "--budget", "fast"}).code == 1);
}

TEST_CASE("run saves every tick as a picture of a video") {
    const Project project;
    const std::string file = (project.root / "film.y4m").string();
    const Output good =
        project.kiln({"run", "--headless", "--frames", "3", "--size", "64x32", "--film", file});
    REQUIRE_MESSAGE(good.code == 0, good.err);
    const std::string film = kiln::read_file(file).value();
    const std::string header = "YUV4MPEG2 W64 H32 F60:1 Ip A1:1 C420jpeg\n";
    CHECK(film.starts_with(header + "FRAME\n"));
    CHECK(film.size() == header.size() + 3 * (6 + 64 * 32 * 3 / 2));
    // Statistics are in the picture.
    const std::filesystem::path settings = project.root / "project.json";
    kiln::Json changed = kiln::Json::parse(kiln::read_file(settings).value());
    changed["show_statistics"] = true;
    REQUIRE(!kiln::write_file(settings, changed.dump()));
    REQUIRE(project.kiln({"run", "--headless", "--frames", "3", "--size", "64x32", "--film", file})
                .code == 0);
    const std::string with_numbers = kiln::read_file(file).value();
    CHECK(with_numbers.size() == film.size());
    CHECK(with_numbers != film);
    CHECK(project.kiln({"run", "--headless", "--frames", "1", "--size", "63x32", "--film", file})
              .err.find("even") != std::string::npos);
}

TEST_CASE("pictures of videos have the colors that players expect") {
    const auto film = [](std::array<uint8_t, 3> color) {
        kiln::Image image;
        image.width = 2;
        image.height = 2;
        for (int i = 0; i < 4; ++i) {
            for (const uint8_t value : color) image.pixels.push_back(static_cast<std::byte>(value));
            image.pixels.push_back(std::byte{255});
        }
        std::vector<int> bytes;
        for (const char byte : kiln::to_yuv420(image)) bytes.push_back(static_cast<uint8_t>(byte));
        return bytes;
    };
    CHECK(film({0, 0, 0}) == std::vector<int>{16, 16, 16, 16, 128, 128});
    CHECK(film({255, 255, 255}) == std::vector<int>{235, 235, 235, 235, 128, 128});
    // From the tables of BT.709
    CHECK(film({255, 0, 0}) == std::vector<int>{63, 63, 63, 63, 102, 240});
    CHECK(film({0, 0, 255}) == std::vector<int>{32, 32, 32, 32, 240, 118});
}

TEST_CASE("run simulates, prints an entity, and reports script errors") {
    const Project project;
    const auto write = [&](const char* file, const std::string& text) {
        REQUIRE_FALSE(kiln::write_file(project.root / file, text).has_value());
    };
    write("scenes/main.scene.json",
          R"({"entities": {"a": {"transform": {}, "script": {"source": "a.lua"}}}})");
    write("a.lua",
          "function update()\nif input.down('right') then log('go')\n"
          "entity.transform.position = vec3(time.tick, 0, 0) end end");
    write("keys.txt", "4 tap right\n");
    const std::string keys = (project.root / "keys.txt").string();
    const Output good =
        project.kiln({"run", "--headless", "--frames", "10", "--input", keys, "--inspect", "a"});
    CHECK(good.code == 0);
    CHECK(good.out.starts_with("go\n"));
    CHECK(good.out.find("\"position\": [4, 0, 0]") != std::string::npos);

    write("a.lua", "function update()\nnope() end");
    CHECK(project.kiln({"validate"}).code == 0);
    const Output bad = project.kiln({"run", "--headless"});
    CHECK(bad.code == 1);
    CHECK(bad.err.starts_with("a.lua:2: error:"));

    write("a.lua", "function update(");
    CHECK(project.kiln({"validate"}).err.starts_with("a.lua:1: error:"));
    CHECK(project.kiln({"run", "--headless", "--frames", "x"}).code == 1);
}

TEST_CASE("sounds are checked, listed, and recorded") {
    const Project project;
    const auto write_scene = [&](const std::string& source) {
        const std::string scene = R"({"entities": {"a": {"audio_source": )" + source + "}}}";
        REQUIRE_FALSE(kiln::write_file(project.root / "scenes/main.scene.json", scene).has_value());
        return project.kiln({"validate"}).err;
    };
    const std::string beep = (project.root / "beep.wav").string();
    REQUIRE_FALSE(kiln::write_wav(beep, std::vector<float>(96000, 0.5f)).has_value());
    CHECK(write_scene(R"({"clip": "bep.wav"})").find("beep.wav") != std::string::npos);
    CHECK(write_scene(R"({"clip": "beep.wav", "group": "music"})").find("audio_groups") !=
          std::string::npos);
    CHECK(write_scene(R"({"clip": "beep.wav", "max_distance": 1})").find("max_distance") !=
          std::string::npos);
    CHECK(write_scene(R"({"clip": "beep.wav", "volume": 0.5})").empty());

    const std::string mix = (project.root / "mix.wav").string();
    const Output played = project.kiln(
        {"run", "--headless", "--frames", "30", "--sounds", "--record", mix, "--json"});
    REQUIRE_MESSAGE(played.code == 0, played.out);
    CHECK(kiln::Json::parse(played.out)["sounds"][0]["entity"] == "a");
    const Output inspected = project.kiln({"inspect", "mix.wav"});
    REQUIRE(inspected.code == 0);
    CHECK(kiln::Json::parse(inspected.out)["seconds"] == 0.5);
    CHECK(kiln::Json::parse(inspected.out)["peak"].get<float>() ==
          doctest::Approx(0.25f).epsilon(0.001));
    // The same number all the time is the lowest note there is, apart from the edges.
    CHECK(kiln::Json::parse(inspected.out)["below_250_hz"].get<float>() > 0.2f);
    CHECK(kiln::Json::parse(inspected.out)["above_4000_hz"].get<float>() < 0.02f);
    CHECK(project.kiln({"run", "--record", mix}).err.find("--headless") != std::string::npos);

    CHECK(write_scene(R"({"clip": "beep.wav"}, "audio_effect": {"low_pass": 700})").empty());
    CHECK(
        write_scene(R"({"clip": "beep.wav"}, "audio_effect": {"low_pass": 7})").find("low_pass") !=
        std::string::npos);
    CHECK(write_scene(R"({"clip": "beep.wav"}, "audio_effect": {"applies_to": "group"})")
              .find("names none") != std::string::npos);
    CHECK(write_scene(
              R"({"clip": "beep.wav"}, "audio_effect": {"applies_to": "group", "group": "x"})")
              .find("audio_groups") != std::string::npos);
    CHECK(write_scene(R"({"clip": "beep.wav"}}, "b": {"audio_effect": {"reverb": 1})")
              .find("no audio_source") != std::string::npos);
}

TEST_CASE("test runs each test on a fresh scene and reports failures") {
    const Project project;
    const auto write = [&](const char* file, const std::string& text) {
        REQUIRE_FALSE(kiln::write_file(project.root / file, text).has_value());
    };
    fs::remove(project.root / "tests/turn.test.lua");
    CHECK(project.kiln({"test"}).err.find("has no tests") != std::string::npos);
    write("a.test.lua", R"(
        function test_moves() world.find("box").transform.position = vec3(9, 9, 9); step(2)
            expect(time.tick == 1) end
        function test_starts_fresh() expect(world.find("box").transform.position.y == 0.5) end
        function helper() expect(false) end)");
    CHECK(project.kiln({"test"}).out == "2 passed, 0 failed\n");
    write("b.test.lua", "function test_bad()\nexpect(1 == 2, 'one is not two') end");
    const Output bad = project.kiln({"test"});
    CHECK(bad.code == 1);
    CHECK(bad.out == "2 passed, 1 failed\n");
    CHECK(bad.err == "b.test.lua:2: error: one is not two (in test_bad)\n");
    CHECK(project.kiln({"test", "moves"}).out == "1 passed, 0 failed\n");
    write("c.test.lua", "function test_talks() log('height', 3) end");
    CHECK(project.kiln({"test", "talks"}).out == "test_talks: height 3\n1 passed, 0 failed\n");
    CHECK(
        project.kiln({"test", "talks", "--json"}).out.find("\"log\":[\"test_talks: height 3\"]") !=
        std::string::npos);
}

TEST_CASE("export copies the program and only what the game needs") {
    const Project project;
    const auto add = [&](const char* path, const char* text) {
        REQUIRE_FALSE(kiln::write_file(project.root / path, text));
    };
    add("project.json", R"({"name": "My Game 2!", "main_scene": "scenes/main.scene.json"})");
    add("scenes/main.scene.json",
        R"({"entities": {"a": {"script": {"source": "scripts/a.lua"}}}})");
    add("scripts/a.lua",
        "function update() log(time.tick) if time.tick == 3 then world.quit() end end");
    add("tests/a.test.lua", "function test_a() end");
    add("tools/make.py", "print()");
    add("save.json", "{}");
    const fs::path player = project.folder.path / "player.exe";
    REQUIRE_FALSE(kiln::write_file(player, "not a real program"));
    const fs::path target = project.folder.path / "out";

    const Output output =
        project.kiln({"export", target.string(), "--player", player.string(), "--json"});
    CHECK_MESSAGE(output.code == 0, output.out);
    CHECK(fs::exists(target / "my-game-2.exe"));
    CHECK(fs::exists(target / "game/scripts/a.lua"));
    CHECK_FALSE(fs::exists(target / "game/tests/a.test.lua"));
    CHECK_FALSE(fs::exists(target / "game/tools/make.py"));
    CHECK_FALSE(fs::exists(target / "game/save.json"));

    std::ostringstream out;
    std::ostringstream err;
    CHECK(kiln::run_player({"--headless"}, target / kiln::kGameFolder, {}, out, err) == 0);
    CHECK(out.str() == "0\n1\n2\n3\n");
    CHECK(kiln::run_player({"--project"}, target / kiln::kGameFolder, {}, out, err) == 1);

    SUBCASE("not over other files") {
        CHECK(project.kiln({"export", target.string(), "--player", player.string()}).code == 1);
    }
    SUBCASE("not into the project itself") {
        const fs::path inside = project.root / "out";
        CHECK(project.kiln({"export", inside.string(), "--player", player.string()}).code == 1);
        CHECK_FALSE(fs::exists(inside));
    }
    SUBCASE("not with mistakes in the project") {
        add("scripts/a.lua", "function");
        const fs::path other = project.folder.path / "other";
        CHECK(project.kiln({"export", other.string(), "--player", player.string()}).code == 1);
        CHECK_FALSE(fs::exists(other));
    }
}

TEST_CASE("export makes an app for macOS") {
    const Project project;
    REQUIRE_FALSE(kiln::write_file(project.root / "project.json",
                                   R"({"name": "You & <Me>", "main_scene": "main.scene.json"})"));
    REQUIRE_FALSE(kiln::write_file(project.root / "main.scene.json", R"({"entities": {}})"));
    const bool on_mac = std::string(kiln::extension_platform()) == "macos";
    // macOS signs the app, which only works with a real program.
    fs::path player = kiln::program_folder() / "kiln_player";
    if (!on_mac) {
        player = project.folder.path / "mac_player";
        REQUIRE_FALSE(kiln::write_file(player, "\xcf\xfa\xed\xfe and more"));
        REQUIRE_FALSE(kiln::write_file(project.folder.path / kiln::kMoltenVk, "a library"));
    }
    const fs::path target = project.folder.path / "out";
    const Output output = project.kiln({"export", target.string(), "--player", player.string()});
    CHECK_MESSAGE(output.code == 0, output.err);
    const fs::path app = target / "you-me.app/Contents";
    CHECK(fs::exists(app / "MacOS/you-me"));
    CHECK(fs::exists(app / "Frameworks" / kiln::kMoltenVk));
    CHECK(fs::exists(app / "Resources/game/main.scene.json"));
    CHECK(kiln::read_file(app / "Info.plist").value().find("You &amp; &lt;Me>") !=
          std::string::npos);
    CHECK(fs::exists(app / "_CodeSignature") == on_mac);
    // Nothing else is next to the app.
    CHECK(std::distance(fs::directory_iterator(target), fs::directory_iterator()) == 1);
    if (!on_mac) return;
    const fs::path log = project.folder.path / "log.txt";
    const auto played =
        kiln::run_program(app / "MacOS/you-me", {"--headless", "--frames", "3"}, log);
    REQUIRE(played.ok());
    CHECK_MESSAGE(played.value() == 0, kiln::read_file(log).value());
}

TEST_CASE("bad usage fails with help") {
    CHECK(run({}).code == 1);
    CHECK(run({"--help"}).code == 0);
    CHECK(run({"validate", "--jsn"}).err.find("--json") != std::string::npos);
    CHECK(run({"new"}).err.find("usage: kiln new <folder>") != std::string::npos);
}

TEST_CASE("import turns a URDF file into a prefab that works") {
    const Project project;
    const fs::path robot = project.folder.path / "arm_description";
    fs::create_directories(robot / "meshes");
    fs::copy_file(fs::path(KILN_TEST_DATA) / "lamp.stl", robot / "meshes" / "lamp.stl");
    REQUIRE_FALSE(kiln::write_file(robot / "arm.urdf", R"(<robot name="arm">
        <material name="dark red"><color rgba="0.5 0 0 1"/></material>
        <link name="base"><collision><geometry><box size="1 1 1"/></geometry></collision></link>
        <link name="lamp">
          <inertial><mass value="1"/></inertial>
          <visual><geometry><mesh filename="package://arm_description/meshes/lamp.stl"/></geometry>
            <material name="dark red"/></visual>
          <collision><geometry><mesh filename="package://arm_description/meshes/lamp.stl"/></geometry></collision>
        </link>
        <joint name="turn" type="revolute"><parent link="base"/><child link="lamp"/>
          <origin xyz="0 0 0.6"/><axis xyz="0 0 1"/><limit lower="-1" upper="1" effort="10"/></joint>
        </robot>)"));
    const std::string source = (robot / "arm.urdf").string();
    const Output imported = project.kiln({"import", source, "prefabs/arm.prefab.json", "--fixed"});
    CAPTURE(imported.err);
    REQUIRE(imported.code == 0);
    CHECK(imported.out == "wrote prefabs/arm.prefab.json\n");
    CHECK(fs::exists(project.root / "meshes" / "arm" / "lamp.stl"));
    CHECK(fs::exists(project.root / "materials" / "arm" / "dark_red.material.json"));
    REQUIRE_FALSE(kiln::write_file(project.root / "arm.scene.json", R"({"entities": {
        "arm": {"prefab": "prefabs/arm.prefab.json", "transform": {"position": [0, 3, 0]}}}})"));
    CHECK(project.kiln({"validate"}).code == 0);
    // Its base is held, so it does not fall.
    const Output run = project.kiln({"run", "arm.scene.json", "--headless", "--frames", "30",
                                     "--inspect", "arm/lamp", "--json"});
    REQUIRE(run.code == 0);
    const kiln::Json lamp = kiln::Json::parse(run.out)["entity"];
    CHECK(lamp["transform"]["position"][1].get<float>() == doctest::Approx(0.6f).epsilon(0.01));

    const Output again = project.kiln({"import", source, "prefabs/arm.prefab.json"});
    CHECK(again.code == 1);
    CHECK(again.err.find("already exists") != std::string::npos);
    CHECK(project.kiln({"import", source, "arm.json"}).code == 1);
}
