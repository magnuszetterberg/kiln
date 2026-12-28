#pragma once

// Games with extensions, for tests.

#include <doctest/doctest.h>

#include <cstring>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "kiln/cli/cli.h"
#include "kiln/core/text.h"
#include "kiln/platform/dynamic_library.h"
#include "kiln/scene/extensions.h"
#include "kiln/scene/project.h"
#include "kiln/sim/simulation.h"
#include "temp_folder.h"

namespace fs = std::filesystem;

inline const kiln_core* core = nullptr;
// What the extension of the current test has done.
inline std::vector<std::string> history;

// Finds the interface, and describes an extension that does nothing.
inline void begin(kiln_setup* setup, kiln_get get, const char* name = "test") {
    core = static_cast<const kiln_core*>(get(setup, KILN_CORE));
    REQUIRE(core != nullptr);
    kiln_description description{};
    description.name = name;
    description.version = "1";
    description.doc = "Made for a test";
    core->describe(setup, &description);
}

inline kiln_value number(double value) {
    kiln_value result{KILN_NUMBER, 0, {}};
    result.as.number = value;
    return result;
}
inline kiln_value text(const char* value) {
    kiln_value result{KILN_TEXT, static_cast<uint32_t>(std::strlen(value)), {}};
    result.as.text = value;
    return result;
}

inline kiln_field field(const char* name, int32_t type) {
    kiln_field result{};
    result.name = name;
    result.type = type;
    result.doc = "A field";
    return result;
}

inline std::shared_ptr<const kiln::Extensions> load(
    const std::vector<kiln::Extensions::Main>& mains, kiln::Errors& errors) {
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
inline std::string problem_of(kiln::Extensions::Main main) {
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
