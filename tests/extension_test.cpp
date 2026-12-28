#include "kiln/scene/extensions.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <set>
#include <sstream>
#include <thread>

#include "kiln/cli/cli.h"
#include "kiln/core/text.h"
#include "kiln/platform/dynamic_library.h"
#include "kiln/scene/project.h"
#include "kiln/sim/simulation.h"
#include "temp_folder.h"

namespace {

namespace fs = std::filesystem;

const kiln_core* core = nullptr;
// What the extension of the current test has done.
std::vector<std::string> history;

// Finds the interface, and describes an extension that does nothing.
void begin(kiln_setup* setup, kiln_get get, const char* name = "test") {
    core = static_cast<const kiln_core*>(get(setup, KILN_CORE));
    REQUIRE(core != nullptr);
    kiln_description description{};
    description.name = name;
    description.version = "1";
    description.doc = "Made for a test";
    core->describe(setup, &description);
}

kiln_value number(double value) {
    kiln_value result{KILN_NUMBER, 0, {}};
    result.as.number = value;
    return result;
}
kiln_value text(const char* value) {
    kiln_value result{KILN_TEXT, static_cast<uint32_t>(std::strlen(value)), {}};
    result.as.text = value;
    return result;
}

kiln_field field(const char* name, int32_t type) {
    kiln_field result{};
    result.name = name;
    result.type = type;
    result.doc = "A field";
    return result;
}

std::shared_ptr<const kiln::Extensions> load(const std::vector<kiln::Extensions::Main>& mains,
                                             kiln::Errors& errors) {
    std::vector<kiln::Extensions::Source> sources;
    for (const auto main : mains) sources.push_back({main, "test.extension.json"});
    return kiln::Extensions::create(sources, {}, errors);
}

// A game with extensions that are part of the test.
struct Game {
    explicit Game(const std::vector<kiln::Extensions::Main>& mains, const std::string& script = "",
                  const std::string& components = "") {
        history.clear();
        settings.loaded_extensions = load(mains, errors);
        for (const kiln::Error& error : errors) FAIL(error.message);
        write("a.lua", script);
        write("a.scene.json",
              R"({"entities": {"a": {"transform": {}, "script": {"source": "a.lua"})" + components +
                  "}}}");
        simulation =
            std::make_unique<kiln::Simulation>(open(), folder.path, settings, 7, "a.scene.json");
    }

    void write(const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content).has_value());
    }
    std::unique_ptr<kiln::World> open() {
        kiln::Errors problems;
        auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", problems,
                                      settings.component_types());
        for (const kiln::Error& error : problems) FAIL(error.message);
        return world;
    }
    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) simulation->step(errors);
    }
    std::string log() {
        std::string all;
        for (const std::string& line : simulation->take_log()) all += line + "\n";
        return all;
    }
    std::string error() {
        REQUIRE(errors.size() == 1);
        return errors[0].message + "|" + errors[0].hint;
    }

    TempFolder folder;
    kiln::ProjectSettings settings;
    std::unique_ptr<kiln::Simulation> simulation;
    kiln::Errors errors;
};

// The only problem that is found when this extension is loaded.
std::string problem_of(kiln::Extensions::Main main) {
    kiln::Errors errors;
    const auto extensions = load({main}, errors);
    CHECK(extensions->all().empty());
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].file == "test.extension.json");
    CHECK_FALSE(errors[0].hint.empty());
    return errors[0].message;
}

struct Output {
    int code;
    std::string out;
    std::string err;
};

// A project with the extensions that were built for the tests.
struct Project {
    explicit Project(const std::string& name) {
        const std::string library = name + (windows() ? ".dll" : ".so");
        fs::create_directories(folder.path / "extensions" / name);
        fs::copy_file(fs::path(KILN_TEST_EXTENSIONS) / library,
                      folder.path / "extensions" / name / library);
        manifest = "extensions/" + name + "/" + name + ".extension.json";
        write(manifest,
              "{\"" + std::string(kiln::extension_platform()) + "\": \"" + library + "\"}");
        use("{}");
    }
    static bool windows() { return std::string(kiln::extension_platform()) == "windows_x64"; }

    void write(const std::string& name, const std::string& content) {
        REQUIRE_FALSE(kiln::write_file(folder.path / name, content).has_value());
    }
    void use(const std::string& settings) {
        write("project.json",
              R"({"name": "test", "main_scene": "main.scene.json", "extensions": {")" + manifest +
                  "\": " + settings + "}}");
    }
    Output kiln(std::vector<std::string> arguments) {
        arguments.insert(arguments.end(), {"--project", folder.path.string()});
        std::istringstream in;
        std::ostringstream out;
        std::ostringstream err;
        const int code = kiln::run_cli(arguments, in, out, err);
        return {code, out.str(), err.str()};
    }

    TempFolder folder;
    std::string manifest;
};

const char* kRisingScene = R"({"entities": {
    "balloon": {
        "transform": {"position": [0, 1, 0]},
        "meter": {"goal": 2},
        "script": {"source": "balloon.lua"}
    }
}})";
const char* kRisingScript = R"(
    function update(dt)
        entity.transform.position = entity.transform.position + vec3(0, 0.25, 0)
    end
    function on_meter_reached(height)
        log("reached", height, meter.count(), time.tick)
    end)";

}  // namespace

TEST_CASE("a library adds components, settings, functions, and events to a project") {
    Project project("meter");
    project.write("main.scene.json", kRisingScene);
    project.write("balloon.lua", kRisingScript);
    CHECK(project.kiln({"validate"}).out == "ok\n");
    CHECK(project.kiln({"run", "--headless", "--frames", "10"}).out == "reached 2 1 3\n");

    // 4 meters are only 2 of these units.
    project.use(R"({"scale": 0.5})");
    CHECK(project.kiln({"run", "--headless", "--frames", "20"}).out == "reached 2 1 11\n");

    const kiln::Json schema = kiln::Json::parse(project.kiln({"schema", "--json"}).out);
    const kiln::Json& meter = schema["extensions"]["meter"];
    CHECK(meter["settings"]["scale"]["default"] == 1);
    CHECK(meter["components"]["meter"]["fields"].contains("goal"));
    CHECK(meter["functions"].contains("meter.count() -> number"));
    CHECK(meter["events"].contains("on_meter_reached(height)"));
    CHECK_FALSE(schema["components"].contains("meter"));

    // The settings and the component stay when files are formatted.
    CHECK(project.kiln({"format", "project.json", "main.scene.json"}).code == 0);
    CHECK(project.kiln({"validate"}).out == "ok\n");
    const std::string scene = kiln::read_file(project.folder.path / "main.scene.json").value();
    CHECK(scene.find("\"meter\": {\"goal\": 2}") != std::string::npos);
    CHECK(project.kiln({"inspect", "balloon", "meter", "--json"}).out ==
          "{\"goal\":2,\"height\":0}\n");
}

TEST_CASE("tests of a game can use its extensions") {
    Project project("meter");
    project.write("main.scene.json", kRisingScene);
    project.write("balloon.lua", kRisingScript);
    project.write("a.test.lua", R"(
        local before = meter.count
        function test_rising()
            step(10)
            expect(before() == 1)
            expect(world.find("balloon").meter.height > 3)
        end
        function test_again() step(1) expect(meter.count() == 0) end)");
    CHECK(project.kiln({"test"}).out.find("2 passed, 0 failed") != std::string::npos);
}

TEST_CASE("mistakes with extensions are found with their place") {
    Project project("meter");
    project.write("balloon.lua", kRisingScript);
    project.write("main.scene.json", R"({"entities": {"a": {"meter": {"gool": 1}}}})");
    std::string problems = project.kiln({"validate"}).err;
    CHECK(problems.find("meter has no field \"gool\"") != std::string::npos);
    CHECK(problems.find("did you mean \"goal\"?") != std::string::npos);

    project.write("main.scene.json", kRisingScene);
    project.use(R"({"scale": 0})");
    problems = project.kiln({"validate"}).err;
    CHECK(problems.find("project.json:1: error: meter.scale must be at least 0.001") !=
          std::string::npos);

    project.use("{}");
    project.write(project.manifest, R"({"linux_x64": "x.so", "windows_x64": "x.dll"})");
    CHECK(project.kiln({"validate"}).err.find("does not exist") != std::string::npos);
    project.write(project.manifest,
                  R"({"linux_x64": "../../../x.so", "windows_x64": "../../../x.dll"})");
    CHECK(project.kiln({"validate"}).err.find("is outside of the project") != std::string::npos);
    project.write(project.manifest, "{}");
    CHECK(project.kiln({"validate"}).err.find("no library for") != std::string::npos);
    project.write(project.manifest, R"({"linux_x64": "x.so", "windows_x64": "x.dll"})");
    for (const char* name : {"x.so", "x.dll"}) {
        project.write("extensions/meter/" + std::string(name), "not a library");
    }
    CHECK(project.kiln({"validate"}).err.find("cannot load this library") != std::string::npos);

    project.manifest = "extensions/meter/metre.extension.json";
    project.use("{}");
    CHECK(project.kiln({"validate"}).err.find("did you mean \"extensions/meter/meter") !=
          std::string::npos);
    // It still helps to repair the project.
    const Output schema = project.kiln({"schema", "--json"});
    CHECK(kiln::Json::parse(schema.out)["components"].contains("transform"));
    CHECK(schema.err.find("there is no extension") != std::string::npos);
}

TEST_CASE("exported games have the library for their platform, and no other") {
    Project project("meter");
    project.write("main.scene.json", kRisingScene);
    project.write("balloon.lua", kRisingScript);
    project.write("extensions/meter/other.so", "library");
    project.write("extensions/meter/other.dll", "library");
    const std::string own = Project::windows() ? "meter.dll" : "meter.so";
    project.write(project.manifest,
                  Project::windows() ? R"({"windows_x64": "meter.dll", "linux_x64": "other.so"})"
                                     : R"({"linux_x64": "meter.so", "windows_x64": "other.dll"})");
    TempFolder target;
    const auto exported = [&](const std::string& player) {
        REQUIRE_FALSE(kiln::write_file(target.path / player, "a player").has_value());
        const Output output = project.kiln({"export", (target.path / ("for_" + player)).string(),
                                            "--player", (target.path / player).string()});
        CHECK(output.err == "");
        std::set<std::string> libraries;
        for (const auto& file : fs::recursive_directory_iterator(target.path / ("for_" + player))) {
            const std::string ending = file.path().extension().string();
            if (ending == ".so" || ending == ".dll") {
                libraries.insert(file.path().filename().string());
            }
        }
        return libraries;
    };
    CHECK(exported("linux_player") ==
          std::set<std::string>{Project::windows() ? "other.so" : "meter.so"});
    CHECK(exported("player.exe") ==
          std::set<std::string>{Project::windows() ? "meter.dll" : "other.dll"});

    project.write(project.manifest,
                  "{\"" + std::string(kiln::extension_platform()) + "\": \"" + own + "\"}");
    const std::string other = Project::windows() ? "linux_player" : "player.exe";
    const Output output = project.kiln(
        {"export", (target.path / "missing").string(), "--player", (target.path / other).string()});
    CHECK(output.err.find("no library for") != std::string::npos);
    CHECK_FALSE(fs::exists(target.path / "missing"));
}

TEST_CASE("another thread hands over data without stopping the game") {
    Project project("echo");
    project.write("main.scene.json", R"({"entities": {"a": {"script": {"source": "a.lua"}}}})");
    project.write("a.lua", R"(
        function start() echo.say("a\0b\xff") echo.say("second") end
        function on_echo_heard(text) log(#text, text == "a\0b\xff") end)");
    kiln::Errors errors;
    const kiln::ProjectSettings settings = kiln::load_project(project.folder.path, errors);
    auto world = kiln::load_scene(project.folder.path, project.folder.path / "main.scene.json",
                                  errors, settings.component_types());
    REQUIRE(errors.empty());
    kiln::Simulation simulation(std::move(world), project.folder.path, settings, 1);
    std::vector<std::string> log;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (log.size() < 2 && std::chrono::steady_clock::now() < end) {
        simulation.step(errors);
        for (std::string& line : simulation.take_log()) log.push_back(std::move(line));
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(errors.empty());
    CHECK(log == std::vector<std::string>{"4 true", "6 false"});
}

TEST_CASE("extensions run at fixed places in the tick, in the order of the project") {
    const auto first = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get, "first");
        core->add_step(setup, KILN_AFTER_PHYSICS,
                       [](void*, kiln_context*) { history.push_back("first after physics"); });
        core->add_step(setup, KILN_START_OF_TICK, [](void*, kiln_context* context) {
            kiln_time time{};
            core->time(context, &time);
            history.push_back("first starts tick " + std::to_string(time.tick) + " with seed " +
                              std::to_string(time.seed));
        });
        core->add_function(setup, "note", "first.note(text)", "Remember a text",
                           [](void*, kiln_context*, const kiln_value* arguments, uint32_t) {
                               history.push_back(arguments[0].as.text);
                           });
    };
    const auto second = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get, "second");
        for (const auto& [place, step] : std::initializer_list<std::pair<int32_t, kiln_step>>{
                 {KILN_AFTER_PHYSICS,
                  [](void*, kiln_context*) { history.push_back("second after physics"); }},
                 {KILN_AFTER_ANIMATION,
                  [](void*, kiln_context*) { history.push_back("second after animation"); }},
                 {KILN_AFTER_SCRIPTS,
                  [](void*, kiln_context*) { history.push_back("second after scripts"); }}}) {
            core->add_step(setup, place, step);
        }
    };
    Game game({first, second}, "function update() first.note(\"script\") end");
    game.run(1);
    CHECK(game.errors.empty());
    CHECK(history == std::vector<std::string>{"first starts tick 0 with seed 7", "script",
                                              "second after scripts", "second after animation",
                                              "first after physics", "second after physics"});
}

TEST_CASE("each run of a game has its own state, and hears about scenes") {
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        kiln_description description{};
        description.name = "test";
        description.doc = "Counts";
        description.start = [](kiln_context*) -> void* {
            history.emplace_back("start");
            return new int(0);
        };
        description.stop = [](void* state) {
            history.push_back("stop at " + std::to_string(*static_cast<int*>(state)));
            delete static_cast<int*>(state);
        };
        description.scene = [](void*, kiln_context* context) {
            kiln_entity entity{};
            history.push_back(core->find(context, "b", &entity) != 0 ? "scene b" : "scene a");
        };
        core->describe(setup, &description);
        core->add_step(setup, KILN_START_OF_TICK,
                       [](void* state, kiln_context*) { ++*static_cast<int*>(state); });
    };
    {
        Game game({main},
                  "function update() if time.tick == 2 then "
                  "world.load_scene(\"b.scene.json\") end end");
        game.write("b.scene.json", R"({"entities": {"b": {}}})");
        CHECK(history.empty());
        game.run(5);
        CHECK(game.errors.empty());
        CHECK(history == std::vector<std::string>{"start", "scene a", "scene b"});
        history.clear();
        game.simulation->restart(game.open(), "a.scene.json");
        CHECK(history == std::vector<std::string>{"stop at 5"});
        game.run(1);
    }
    CHECK(history == std::vector<std::string>{"stop at 5", "start", "scene a", "stop at 1"});
}

TEST_CASE("values keep their type and content between Lua and an extension") {
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        core->add_function(
            setup, "same", "test.same(value)", "Returns its argument",
            [](void*, kiln_context* context, const kiln_value* arguments, uint32_t count) {
                if (count > 0) core->answer(context, &arguments[0]);
            });
    };
    Game game({main}, R"(
        function start()
            assert(test.same() == nil and test.same(nil) == nil)
            assert(test.same(true) == true and test.same(false) == false)
            assert(math.type(test.same(3)) == "integer" and test.same(-0.25) == -0.25)
            assert(test.same(1e300) == 1e300 and test.same(math.huge) == math.huge)
            assert(test.same("") == "" and test.same("a\0\xff") == "a\0\xff")
            assert(test.same(vec3(1, 2, 3)) == vec3(1, 2, 3))
            assert(test.same(entity) == entity)
            local all = test.same({list = {1, "two", {3}}, name = {x = vec3(4, 5, 6)}, none = {}})
            assert(#all.list == 3 and all.list[2] == "two" and all.list[3][1] == 3)
            assert(all.name.x.z == 6 and next(all.none) == nil)
            log("done")
        end)");
    game.run(1);
    for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
    CHECK(game.log() == "done\n");
}

TEST_CASE("Lua values that no extension can get are an error in the script") {
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        core->add_function(setup, "take", "test.take(value)", "Takes anything",
                           [](void*, kiln_context*, const kiln_value*, uint32_t) {});
    };
    Game functions({main}, "test.take(print or log)");
    functions.run(1);
    CHECK(functions.error().find("cannot pass a function to an extension") == 0);
    Game loop({main}, "local t = {} t.t = t test.take(t)");
    loop.run(1);
    CHECK(loop.error().find("this table is nested too deeply") == 0);
}

TEST_CASE("components of extensions can have every type of field") {
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        static const char* const options[] = {"calm", "angry"};
        kiln_field fields[] = {
            field("on", KILN_FIELD_TRUTH),    field("speed", KILN_FIELD_NUMBER),
            field("count", KILN_FIELD_WHOLE), field("place", KILN_FIELD_VECTOR),
            field("label", KILN_FIELD_TEXT),  field("mood", KILN_FIELD_CHOICE),
        };
        fields[1].initial = number(0.1);
        fields[1].min = 0.0;
        fields[1].max = INFINITY;
        fields[4].initial = text("new");
        fields[5].options = options;
        fields[5].option_count = 2;
        const kiln_component component{"test_thing", "A thing", fields, 6};
        core->add_component(setup, &component);
        core->add_step(setup, KILN_AFTER_SCRIPTS, [](void*, kiln_context* context) {
            const kiln_entity* entities = nullptr;
            uint32_t count = 0;
            core->entities_with(context, "test_thing", &entities, &count);
            REQUIRE(count == 1);
            CHECK(std::string(core->name(context, entities[0])) == "a");
            kiln_value value{};
            REQUIRE(core->read(context, entities[0], "test_thing", "place", &value) == 1);
            CHECK(value.type == KILN_VECTOR);
            CHECK(value.as.vector[1] == 2.0f);
            REQUIRE(core->read(context, entities[0], "test_thing", "on", &value) == 1);
            CHECK(value.type == KILN_TRUTH);
            const kiln_value mood = text("angry");
            CHECK(core->write(context, entities[0], "test_thing", "mood", &mood) == 1);
            const kiln_value count_now = number(12);
            CHECK(core->write(context, entities[0], "test_thing", "count", &count_now) == 1);
            // Not there, which is not a mistake.
            CHECK(core->read(context, entities[0], "camera", "fov", &value) == 0);
            CHECK(core->read(context, {99, 0}, "test_thing", "on", &value) == 0);
            CHECK(core->name(context, {99, 0}) == nullptr);
        });
    };
    Game game({main}, R"(
        function start()
            local t = entity.test_thing
            log(t.on, t.speed, t.count, t.place, t.label, t.mood)
            t.place = vec3(1, 2, 3)
            local other = world.spawn("other", {test_thing = {speed = 3}})
            log(other.test_thing.speed, other.test_thing.label)
            other:remove("test_thing")
            log(other.test_thing)
        end)",
              R"(, "test_thing": {"label": "one"})");
    game.run(1);
    for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
    CHECK(game.log() == "false 0.1 0 vec3(0, 0, 0) one calm\n3 new\nnil\n");
    const kiln::World& world = game.simulation->world();
    CHECK(kiln::entity_to_json(world, world.find("a"))["test_thing"].dump() ==
          R"({"count":12,"place":[1,2,3],"label":"one","mood":"angry"})");
}

TEST_CASE("events reach one entity or all, after every extension had its turn") {
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        core->add_event(setup, "test_done", "text", "Something is done");
        core->add_function(setup, "later", "test.later(entity, text)", "Sends an event",
                           [](void*, kiln_context* context, const kiln_value* arguments, uint32_t) {
                               const bool one = arguments[0].type == KILN_ENTITY;
                               core->send(context, one ? &arguments[0].as.entity : nullptr,
                                          "test_done", &arguments[1]);
                           });
    };
    Game game({main}, R"(
        function start()
            world.spawn("b", {script = {source = "b.lua"}})
            test.later(nil, "all")
            test.later(entity, "one")
            local gone = world.spawn("gone")
            test.later(gone, "nobody")
            gone:destroy()
            log("sent")
        end
        function on_test_done(text)
            log("a heard", text)
            if text == "one" then test.later(entity, "next") end
        end)");
    game.write("b.lua", "function on_test_done(text) log(\"b heard\", text) end");
    game.run(2);
    CHECK(game.errors.empty());
    CHECK(game.log() == "sent\na heard all\na heard one\na heard next\n");
    game.run(1);
    CHECK(game.log() == "");
}

TEST_CASE("an extension that fails is reported once, and scripts get errors of functions") {
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        core->add_function(setup, "refuse", "test.refuse()", "Fails",
                           [](void*, kiln_context* context, const kiln_value*, uint32_t) {
                               core->fail(context, "no", "ask nicely");
                           });
        core->add_step(setup, KILN_AFTER_PHYSICS, [](void*, kiln_context* context) {
            kiln_time time{};
            core->time(context, &time);
            const kiln_value value = number(-1);
            kiln_entity entity{};
            core->find(context, "a", &entity);
            if (time.tick == 1) core->write(context, entity, "transfrom", "position", &value);
        });
    };
    Game game({main}, R"(
        function update()
            if time.tick < 2 then
                local ok, message = pcall(test.refuse)
                log(ok, message)
            else
                test.refuse()
            end
        end)");
    game.run(1);
    CHECK(game.errors.empty());
    CHECK(game.log().find("no (ask nicely)") != std::string::npos);
    game.run(1);
    CHECK(game.error() ==
          "in the extension \"test\", there is no component \"transfrom\"|did you mean "
          "\"transform\"?");
    game.errors.clear();
    game.run(3);
    CHECK(game.error().find("the extension \"test\" has stopped after an error") == 0);
    CHECK(game.errors[0].file == "a.lua");
}

TEST_CASE("values that do not fit are refused") {
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        core->add_step(setup, KILN_AFTER_PHYSICS, [](void*, kiln_context* context) {
            kiln_entity entity{};
            core->find(context, "a", &entity);
            kiln_value vector{KILN_VECTOR, 0, {}};
            vector.as.vector[0] = NAN;
            kiln_value unknown{42, 0, {}};
            const kiln_value broken = text("\xff");
            const kiln_value name = text("name");
            CHECK(core->write(context, entity, "transform", "position", &vector) == 0);
            CHECK(core->write(context, entity, "transform", "position", &unknown) == 0);
            CHECK(core->write(context, entity, "script", "source", &broken) == 0);
            CHECK(core->write(context, entity, "transform", "position", &name) == 0);
            core->send(context, nullptr, "test_unknown", nullptr);
            core->log(context, "a\xff");
        });
    };
    Game game({main});
    game.run(1);
    std::vector<std::string> messages;
    for (const kiln::Error& error : game.errors) {
        messages.push_back(error.message.substr(error.message.find(", ") + 2));
    }
    CHECK(messages ==
          std::vector<std::string>{"transform.position must have finite numbers",
                                   "transform.position has the type 42, which does not exist",
                                   "script.source must be a text in UTF-8",
                                   "transform.position must be an array of 3 numbers",
                                   "there is no event \"test_unknown\""});
    CHECK(game.log() == "test: a\uFFFD\n");
}

TEST_CASE("a context does nothing on another thread or after the call, and says so") {
    static kiln_context* kept = nullptr;
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        core->add_step(setup, KILN_START_OF_TICK, [](void*, kiln_context* context) {
            kept = context;
            std::thread([context] { core->log(context, "wrong"); }).join();
        });
    };
    Game game({main});
    game.run(1);
    CHECK(game.log() == "");
    CHECK(game.error().find("a kiln_context was used on another thread") != std::string::npos);
    core->log(kept, "wrong");
    CHECK(game.log() == "");
}

TEST_CASE("an inbox keeps the order, waits for the next tick, and has a limit") {
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        kiln_description description{};
        description.name = "test";
        description.doc = "Posts";
        description.start = [](kiln_context* context) -> void* { return core->inbox(context); };
        description.receive = [](void* state, kiln_context* context, uint32_t kind,
                                 const void* data, size_t size) {
            kiln_time time{};
            core->time(context, &time);
            history.push_back(std::to_string(time.tick) + ": " + std::to_string(kind) + " " +
                              std::string(static_cast<const char*>(data), size));
            if (kind == 1) core->post(static_cast<kiln_inbox*>(state), 3, "again", 5);
        };
        core->describe(setup, &description);
        core->add_step(setup, KILN_AFTER_PHYSICS, [](void* state, kiln_context* context) {
            kiln_time time{};
            core->time(context, &time);
            auto* inbox = static_cast<kiln_inbox*>(state);
            if (time.tick == 0) {
                CHECK(core->post(inbox, 1, "one", 3) == 1);
                CHECK(core->post(inbox, 2, nullptr, 0) == 1);
                CHECK(core->post(inbox, 2, nullptr, 1) == 0);
            }
            if (time.tick == 3) {
                const std::string half(size_t{40} << 20, 'x');
                CHECK(core->post(inbox, 4, half.data(), half.size()) == 1);
                CHECK(core->post(inbox, 4, half.data(), half.size()) == 0);
            }
        });
    };
    Game game({main});
    game.run(4);
    CHECK(game.errors.empty());
    CHECK(history == std::vector<std::string>{"1: 1 one", "1: 2 ", "2: 3 again"});
}

TEST_CASE("mistakes in the description of an extension are found when it is loaded") {
    CHECK(problem_of([](kiln_setup*, kiln_get) {}).find("did not describe itself") !=
          std::string::npos);
    CHECK(problem_of([](kiln_setup* setup, kiln_get get) {
              CHECK(get(setup, "core/99") == nullptr);
          }).find("built for another version of Kiln. It needs core/99") != std::string::npos);
    CHECK(problem_of([](kiln_setup* setup, kiln_get get) {
              begin(setup, get, "Face");
          }).find("must have small letters") != std::string::npos);
    CHECK(problem_of([](kiln_setup* setup, kiln_get get) {
              begin(setup, get, "world");
          }).find("already means something else") != std::string::npos);
    CHECK(problem_of([](kiln_setup* setup, kiln_get get) {
              begin(setup, get);
              const kiln_component component{"face", "A face", nullptr, 0};
              core->add_component(setup, &component);
          }).find("must be called \"test\", or \"test_\" and more") != std::string::npos);
    CHECK(problem_of([](kiln_setup* setup, kiln_get get) {
              begin(setup, get);
              kiln_field bad = field("size", KILN_FIELD_NUMBER);
              bad.min = 1.0;
              bad.max = 2.0;
              core->add_setting(setup, &bad);
          }).find("settings.size: its initial value must be at least 1") != std::string::npos);
    CHECK(problem_of([](kiln_setup* setup, kiln_get get) {
              begin(setup, get);
              core->add_step(setup, 9, [](void*, kiln_context*) {});
          }).find("there is no place 9") != std::string::npos);
    CHECK(problem_of([](kiln_setup* setup, kiln_get get) {
              begin(setup, get);
              core->add_function(setup, "go", "test.go()", "Goes", nullptr);
          }).find("the function \"go\" is null") != std::string::npos);

    kiln::Errors errors;
    const auto twice = [](kiln_setup* setup, kiln_get get) { begin(setup, get); };
    CHECK(load({twice, twice}, errors)->all().size() == 1);
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message.find("the same name as test.extension.json") != std::string::npos);
}

TEST_CASE("no extension can take a name that scripts already use") {
    const std::vector<std::string>& reserved = kiln::reserved_names();
    const auto check = [&](const std::string& name) {
        const bool known = std::find(reserved.begin(), reserved.end(), name) != reserved.end();
        CHECK_MESSAGE(known, name);
    };
    Game game({}, "for name in pairs(_G) do log(name) end");
    game.run(1);
    std::istringstream names(game.log());
    // Extension names have small letters only.
    for (std::string name; std::getline(names, name);) {
        if (std::islower(static_cast<unsigned char>(name[0])) != 0) check(name);
    }
    const kiln::Json schema = kiln::scripting_schema();
    const auto word = [](const std::string& text, size_t start) {
        const size_t end = text.find_first_of("(_ ", start);
        return text.substr(start, end - start);
    };
    for (const auto& item : schema["callbacks"].items()) {
        if (item.key().starts_with("on_")) check(word(item.key(), 3));
    }
    for (const auto& item : schema["functions"].items()) {
        if (item.key().starts_with("entity:"))
            check(item.key().substr(7, item.key().find('(') - 7));
    }
    for (const auto& item : schema["tests"]["functions"].items()) {
        check(item.key().substr(0, item.key().find('(')));
    }
}

TEST_CASE("text that is not UTF-8 is cleaned") {
    CHECK(kiln::clean_utf8("a\u00e9\u20ac\U0001F600") == "a\u00e9\u20ac\U0001F600");
    CHECK(kiln::clean_utf8("\xff") == "\uFFFD");
    CHECK(kiln::clean_utf8("\xe2\x82") == "\uFFFD\uFFFD");
    CHECK(kiln::clean_utf8("\xc0\x80") == "\uFFFD\uFFFD");              // longer than needed
    CHECK(kiln::clean_utf8("\xed\xa0\x80z") == "\uFFFD\uFFFD\uFFFDz");  // half of a pair
}

namespace {

const kiln_pose* poses = nullptr;

void begin_posing(kiln_setup* setup, kiln_get get, const char* name = "test") {
    begin(setup, get, name);
    poses = static_cast<const kiln_pose*>(get(setup, KILN_POSE));
    REQUIRE(poses != nullptr);
}

// A mast whose upper half is a second bone, and which has a blend shape of each half.
void write_mast(Game& game) {
    game.write("mast.rig.json", R"({"bones": {
        "top": {"parent": "mast", "position": [0, 1, 0], "tail": [0, 2, 0]},
        "mast": {"position": [0, 0, 0]}}})");
    // Three vertices at (0, 0, 0), (1, 0, 0), and (0, 1, 0), which the shapes move by as much.
    game.write("mast.gltf", R"({"asset": {"version": "2.0"}, "nodes": [{"name": "Sail", "mesh": 0}],
        "buffers": [{"byteLength": 36, "uri":
            "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [0, 0, 0], "max": [1, 1, 0]}],
        "meshes": [{"weights": [0, 0.25], "extras": {"targetNames": ["wide", "bent"]},
            "primitives": [{"attributes": {"POSITION": 0},
                            "targets": [{"POSITION": 0}, {"POSITION": 0}]}]}]})");
    game.write("rise.animation.json", R"({"length": 1, "loop": false, "smooth": false,
        "poses": {"0": {"top": {"position": [0, 0, 0]}}, "1": {"top": {"position": [0, 6, 0]}}},
        "blend_shapes": {"0": {"wide": 0}, "1": {"wide": 0.6}}})");
}

kiln_entity entity_named(kiln_context* context, const char* name) {
    kiln_entity entity{};
    CHECK(core->find(context, name, &entity) == 1);
    return entity;
}

}  // namespace

TEST_CASE("an extension learns what can move in a mesh") {
    Game game({[](kiln_setup* setup, kiln_get get) {
        begin_posing(setup, get);
        core->add_step(setup, KILN_START_OF_TICK, [](void*, kiln_context* context) {
            kiln_model model{};
            REQUIRE(poses->model(context, entity_named(context, "mast"), &model) == 1);
            const uint64_t id = model.id;
            CHECK(id != 0);
            REQUIRE(model.bone_count == 2);
            CHECK(model.bones[0].name == std::string("mast"));
            CHECK(model.bones[0].parent == -1);
            CHECK(model.bones[1].name == std::string("top"));
            CHECK(model.bones[1].parent == 0);
            CHECK(model.bones[1].rest.position[1] == 1.0f);
            CHECK(model.bones[1].rest.rotation[3] == 1.0f);
            REQUIRE(model.shape_count == 2);
            CHECK(model.shapes[0].name == std::string("bent"));
            CHECK(model.shapes[0].rest == 0.25f);
            CHECK(model.shapes[1].name == std::string("wide"));
            REQUIRE(model.part_count == 1);
            const kiln_part& part = model.parts[0];
            CHECK(part.name == std::string("Sail"));
            CHECK(part.low[0] == 0.0f);
            CHECK(part.high[1] == 1.0f);
            CHECK(part.bone == -1);
            REQUIRE(part.shape_count == 2);
            CHECK(part.shapes[1] == 1);

            REQUIRE(poses->model(context, entity_named(context, "twin"), &model) == 1);
            CHECK(model.id == id);
            REQUIRE(poses->model(context, entity_named(context, "bare"), &model) == 1);
            CHECK(model.id != id);
            CHECK(model.bone_count == 0);
            // Nothing in a cube can move, and what is gone has no mesh.
            CHECK(poses->model(context, entity_named(context, "cube"), &model) == 0);
            CHECK(poses->read(context, entity_named(context, "cube"), nullptr, 0, nullptr, 0) == 0);
            CHECK(poses->model(context, {9999, 1}, &model) == 0);
        });
    }});
    write_mast(game);
    game.write("a.scene.json", R"({"entities": {
        "mast": {"mesh": {"source": "mast.gltf", "rig": "mast.rig.json"}},
        "twin": {"mesh": {"source": "mast.gltf", "rig": "mast.rig.json"}},
        "bare": {"mesh": {"source": "mast.gltf"}},
        "cube": {"mesh": {"source": "cube"}}}})");
    game.simulation->restart(game.open(), "a.scene.json");
    game.run(2);
    CHECK(game.errors.empty());
}

TEST_CASE("extensions change a pose on top of the animation, for one tick") {
    Game game({[](kiln_setup* setup, kiln_get get) {
                   begin_posing(setup, get);
                   core->add_step(setup, KILN_AFTER_ANIMATION, [](void*, kiln_context* context) {
                       const kiln_entity mast = entity_named(context, "mast");
                       kiln_time time{};
                       core->time(context, &time);
                       kiln_transform bones[2];
                       float shapes[2];
                       REQUIRE(poses->read(context, mast, bones, 2, shapes, 2) == 1);
                       history.push_back(
                           std::to_string(std::lround(bones[1].position[1] * 100.0f)) + " " +
                           std::to_string(std::lround(shapes[1] * 100.0f)));
                       // Only in the ticks 0 to 29.
                       if (time.tick >= 30) return;
                       bones[1].position[0] += 3.0f;
                       shapes[1] += 0.2f;
                       CHECK(poses->write(context, mast, bones, 2, shapes, 2) == 1);
                   });
               },
               [](kiln_setup* setup, kiln_get get) {
                   begin_posing(setup, get, "second");
                   core->add_step(setup, KILN_AFTER_ANIMATION, [](void*, kiln_context* context) {
                       // Sees what the first one did, and only changes the shapes.
                       const kiln_entity mast = entity_named(context, "mast");
                       kiln_transform bones[2];
                       float shapes[2];
                       REQUIRE(poses->read(context, mast, bones, 2, shapes, 2) == 1);
                       if (bones[1].position[0] != 3.0f) return;
                       shapes[0] = 0.5f;
                       CHECK(poses->write(context, mast, nullptr, 0, shapes, 2) == 1);
                   });
               }});
    write_mast(game);
    game.write("a.scene.json", R"({"entities": {
        "mast": {"mesh": {"source": "mast.gltf", "rig": "mast.rig.json",
                          "blend_shapes": {"bent": 0.1}},
                 "animator": {"animation": "rise.animation.json"}},
        "flag": {"parent": "mast", "bone_attachment": {"bone": "top"}}}})");
    game.simulation->restart(game.open(), "a.scene.json");
    const kiln::World& world = game.simulation->world();
    const auto flag = [&] { return glm::vec3(world.world_matrix(world.find("flag"))[3]); };
    game.run(30);
    REQUIRE(game.errors.empty());
    // Its own changes do not add up from tick to tick: 6 meters and 0.6 in 60 ticks.
    CHECK(history[0] == "110 1");
    CHECK(history[29] == "400 30");
    // What hangs on the bone follows, and the pose for drawing too.
    CHECK(glm::distance(flag(), glm::vec3(3, 4, 0)) < 0.001f);
    const auto drawn = world.pose(world.find("mast"));
    CHECK(glm::distance(glm::vec3((*drawn)[1][3]), glm::vec3(3, 3, 0)) < 0.001f);
    const auto shapes = world.shapes(world.find("mast"));
    CHECK(shapes->is_final);
    CHECK(*shapes->find("wide") == doctest::Approx(0.5f));
    CHECK(*shapes->find("bent") == doctest::Approx(0.5f));
    // As soon as it stops, only the animation is left.
    game.run(1);
    CHECK(glm::distance(flag(), glm::vec3(0, 4.1f, 0)) < 0.001f);
    CHECK_FALSE(world.shapes(world.find("mast"))->is_final);
}

TEST_CASE("extensions can move what has no animator") {
    Game game({[](kiln_setup* setup, kiln_get get) {
        begin_posing(setup, get);
        core->add_step(setup, KILN_AFTER_PHYSICS, [](void*, kiln_context* context) {
            kiln_time time{};
            core->time(context, &time);
            for (const char* name : {"mast", "bare"}) {
                kiln_model model{};
                const kiln_entity entity = entity_named(context, name);
                if (poses->model(context, entity, &model) == 0) continue;
                std::vector<kiln_transform> bones(model.bone_count);
                std::vector<float> shapes(model.shape_count);
                poses->read(context, entity, bones.data(), model.bone_count, shapes.data(),
                            model.shape_count);
                // It is at rest again every time, with what the scene says.
                CHECK(shapes[0] == (model.bone_count > 0 ? 0.75f : 0.25f));
                if (!bones.empty()) CHECK(bones[1].position[1] == 1.0f);
                if (time.tick >= 3) continue;
                if (!bones.empty()) bones[1].position[1] = 5.0f;
                shapes[0] = 1.0f;
                poses->write(context, entity, bones.data(), model.bone_count, shapes.data(),
                             model.shape_count);
            }
        });
    }});
    write_mast(game);
    game.write("a.scene.json", R"({"entities": {
        "mast": {"mesh": {"source": "mast.gltf", "rig": "mast.rig.json",
                          "blend_shapes": {"bent": 0.75}}},
        "flag": {"parent": "mast", "bone_attachment": {"bone": "top"}},
        "bare": {"mesh": {"source": "mast.gltf"}}}})");
    game.simulation->restart(game.open(), "a.scene.json");
    kiln::World& world = game.simulation->world();
    const auto height = [&] { return world.world_matrix(world.find("flag"))[3].y; };
    game.run(3);
    REQUIRE(game.errors.empty());
    CHECK(height() == doctest::Approx(5.0));
    CHECK(*world.shapes(world.find("bare"))->find("bent") == 1.0f);
    game.run(1);
    CHECK(height() == doctest::Approx(1.0));
    // Another mesh in the middle of the game is another model.
    world.get<kiln::Mesh>(world.find("mast"))->source = "cube";
    world.get<kiln::Mesh>(world.find("mast"))->rig = "";
    game.run(2);
    CHECK(game.errors.empty());
}

TEST_CASE("poses that make no sense are refused") {
    static int wrong = 0;
    const auto main = [](kiln_setup* setup, kiln_get get) {
        begin_posing(setup, get);
        core->add_step(setup, KILN_AFTER_ANIMATION, [](void*, kiln_context* context) {
            const kiln_entity mast = entity_named(context, "mast");
            kiln_transform bones[3] = {};
            float shapes[2] = {};
            CHECK(poses->read(context, mast, bones, 2, shapes, 2) == 1);
            if (wrong == 1) bones[1].scale[2] = NAN;
            if (wrong == 2) std::fill_n(bones[0].rotation, 4, 0.0f);
            if (wrong == 3) shapes[1] = INFINITY;
            CHECK(poses->write(context, mast, bones, wrong == 0 ? 3 : 2, shapes, 2) == 0);
        });
    };
    const char* const expected[] = {"has 2 bones, and not 3", "the bone \"top\"",
                                    "the bone \"mast\"", "the blend shape \"wide\""};
    for (wrong = 0; wrong < 4; ++wrong) {
        Game game({main});
        write_mast(game);
        game.write("a.scene.json", R"({"entities": {
            "mast": {"mesh": {"source": "mast.gltf", "rig": "mast.rig.json"}}}})");
        game.simulation->restart(game.open(), "a.scene.json");
        game.run(3);
        CHECK(game.error().find(expected[wrong]) != std::string::npos);
    }
}

TEST_CASE("extensions know where entities are in the world") {
    Game game({[](kiln_setup* setup, kiln_get get) {
        begin(setup, get);
        core->add_step(setup, KILN_START_OF_TICK, [](void*, kiln_context* context) {
            kiln_transform world{};
            REQUIRE(core->world_transform(context, entity_named(context, "hand"), &world) == 1);
            CHECK(world.position[0] == doctest::Approx(1.0));
            CHECK(world.position[2] == doctest::Approx(-4.0));
            CHECK(world.rotation[1] == doctest::Approx(std::sqrt(0.5)));
            CHECK(world.rotation[3] == doctest::Approx(std::sqrt(0.5)));
            CHECK(world.scale[0] == doctest::Approx(2.0));
            CHECK(core->world_transform(context, {9999, 1}, &world) == 0);
        });
    }});
    game.write("a.scene.json", R"({"entities": {
        "arm": {"transform": {"position": [1, 0, 0], "rotation": [0, 90, 0], "scale": [2, 2, 2]}},
        "hand": {"parent": "arm", "transform": {"position": [2, 0, 0]}}}})");
    game.simulation->restart(game.open(), "a.scene.json");
    game.run(1);
    CHECK(game.errors.empty());
}

TEST_CASE("a library sways a bone and a blend shape") {
    Project project("sway");
    Game files({});
    write_mast(files);
    for (const char* name : {"mast.gltf", "mast.rig.json"}) {
        project.write(name, kiln::read_file(files.folder.path / name).value());
    }
    const auto run = [&](const std::string& sway) {
        project.write("main.scene.json", R"({"entities": {
            "mast": {"mesh": {"source": "mast.gltf", "rig": "mast.rig.json"}, "sway": )" +
                                             sway +
                                             R"(},
            "flag": {"parent": "mast", "bone_attachment": {"bone": "top"}, "transform": {}},
            "tip": {"parent": "flag", "transform": {"position": [0, 1, 0]}}}})");
        project.write("a.test.lua", R"(function test_it()
            local low, high = 0, 0
            for i = 1, 120 do
                step(1)
                local z = world.find("tip").world_position.z
                low, high = math.min(low, z), math.max(high, z)
            end
            expect(math.abs(high - 0.5) < 0.01 and math.abs(low + 0.5) < 0.01, low, high)
        end)");
        return project.kiln({"test"});
    };
    const Output good = run(R"({"bone": "top", "degrees": 30, "seconds": 2, "shape": "wide"})");
    CHECK_MESSAGE(good.code == 0, good.out, good.err);
    const Output bad = run(R"({"bone": "tip"})");
    CHECK(bad.code != 0);
    CHECK((bad.out + bad.err).find("no bone") != std::string::npos);
}
