#include <charconv>
#include <memory>
#include <ostream>
#include <utility>

#include "kiln/audio/mixer.h"
#include "kiln/cli/command.h"
#include "kiln/core/text.h"
#include "kiln/render/image_io.h"
#include "kiln/render/renderer.h"
#include "kiln/runtime/window_loop.h"
#include "kiln/scene/project.h"
#include "kiln/sim/animations.h"
#include "kiln/sim/simulation.h"

namespace kiln {
namespace {

bool parse_number(const std::string& text, uint32_t& value) {
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc() && result.ptr == end;
}

// Reads a whole-number option, or keeps the value if the option is not given.
void read_number(const Context& context, const std::string& name, uint32_t& value, Errors& errors) {
    const std::string text = context.option(name);
    if (!text.empty() && !parse_number(text, value)) {
        errors.push_back({name + " must be a whole number, got \"" + text + "\"",
                          "for example " + name + " 60"});
    }
}

// Renders the world and saves one target. Returns details for --json.
Json capture(const Context& context, const ProjectSettings& settings, const World& world, Ui& ui,
             const std::string& file, Errors& errors) {
    uint32_t width = static_cast<uint32_t>(settings.width);
    uint32_t height = static_cast<uint32_t>(settings.height);
    const std::string size = context.option("--size");
    const size_t split = size.find('x');
    if (!size.empty() &&
        (split == std::string::npos || !parse_number(size.substr(0, split), width) ||
         !parse_number(size.substr(split + 1), height))) {
        errors.push_back(
            {"invalid size \"" + size + "\"", "write it as WIDTHxHEIGHT, for example 640x360"});
        return {};
    }
    AssetCache assets(context.project);
    const RenderScene scene = extract_render_scene(
        world, assets, ui, {static_cast<float>(width), static_cast<float>(height)}, errors);
    if (!errors.empty()) return {};
    const auto fail = [&](const Error& error) {
        errors.push_back(error);
        return Json();
    };
    const auto device = GpuDevice::create({context.option("--gpu"), false});
    if (!device.ok()) return fail(device.error());
    const auto renderer =
        Renderer::create(*device.value(), width, height, renderer_options(settings));
    if (!renderer.ok()) return fail(renderer.error());
    do {
        renderer.value()->render(scene);
    } while (!renderer.value()->settled());
    const Result<Image> image = renderer.value()->capture(context.option("--target", "final"));
    if (!image.ok()) return fail(image.error());
    if (const auto error = write_image(file, image.value())) return fail(*error);

    Json passes = Json::object();
    for (const PassTiming& timing : renderer.value()->timings()) {
        passes[timing.pass] = {{"gpu_ms", number_to_json(timing.gpu_ms)}};
    }
    return {{"file", file}, {"gpu", device.value()->info().name}, {"passes", std::move(passes)}};
}

struct LoadedScene {
    ProjectSettings settings;
    std::unique_ptr<World> world;
};

LoadedScene load(const Context& context, size_t scene_argument, Errors& errors) {
    LoadedScene loaded;
    loaded.settings = load_project(context.project, errors);
    if (!errors.empty()) return loaded;
    const std::string scene = context.arguments.size() > scene_argument
                                  ? context.arguments[scene_argument]
                                  : loaded.settings.main_scene;
    loaded.world = load_scene(context.project, context.project / scene, errors);
    return loaded;
}

}  // namespace

int run_capture(Context& context) {
    Errors errors;
    const LoadedScene loaded = load(context, 1, errors);
    if (!errors.empty()) return report(context, errors);
    // Animated meshes show the first moment of their animation.
    Animations(*loaded.world, context.project).update(0.0f, errors);
    if (!errors.empty()) return report(context, errors);
    Json result = {{"ok", true}};
    Ui ui(loaded.settings.width, loaded.settings.height, context.project);
    const Json details =
        capture(context, loaded.settings, *loaded.world, ui, context.arguments[0], errors);
    if (!errors.empty()) return report(context, errors);
    result.update(details);
    if (context.json) print(context, result);
    return 0;
}

int run_game(Context& context) {
    const bool headless = !context.option("--headless").empty();
    Errors errors;
    uint32_t frames = headless ? 60 : 0;
    uint32_t seed = 1;
    read_number(context, "--frames", frames, errors);
    read_number(context, "--seed", seed, errors);
    for (const char* option : {"--input", "--record"}) {
        if (!headless && !context.option(option).empty()) {
            errors.push_back(
                {std::string(option) + " only works without a window", "add --headless"});
        }
    }
    InputScript keys;
    if (const std::string file = context.option("--input"); !file.empty()) {
        const Result<std::string> text = read_file(file);
        if (text.ok()) {
            keys = InputScript::parse(text.value(), file, errors);
        } else {
            errors.push_back(text.error());
        }
    }
    if (!errors.empty()) return report(context, errors);
    LoadedScene loaded = load(context, 0, errors);
    if (!errors.empty()) return report(context, errors);

    Simulation simulation(std::move(loaded.world), context.project, loaded.settings, seed);
    Json log = Json::array();
    const auto write_log = [&](const std::string& line) {
        if (context.json) {
            log.push_back(line);
        } else {
            context.out << line << std::endl;
        }
    };
    const std::string recording = context.option("--record");
    if (headless) {
        Mixer mixer;
        std::vector<float> samples;
        for (uint32_t frame = 0; frame < frames && errors.empty(); ++frame) {
            keys.apply(simulation.tick(), simulation.input());
            simulation.step(errors);
            for (const std::string& line : simulation.take_log()) write_log(line);
            if (recording.empty()) continue;
            mixer.sync(simulation.audio());
            // Counted from the start, because a tick need not be a whole number of samples.
            const size_t end = static_cast<size_t>(
                simulation.tick() * kSampleRate / static_cast<uint64_t>(loaded.settings.tick_rate));
            const size_t start = samples.size();
            samples.resize(end * 2);
            mixer.mix(samples.data() + start, end - start / 2);
        }
        if (!recording.empty() && errors.empty()) {
            if (const auto error = write_wav(recording, samples)) errors.push_back(*error);
        }
    } else {
        run_in_window(simulation, loaded.settings, context.project,
                      {context.option("--gpu"), frames, {}}, write_log, errors);
    }
    if (!errors.empty()) return report(context, errors);

    Json result = {{"ok", true}, {"ticks", simulation.tick()}, {"log", std::move(log)}};
    if (const std::string name = context.option("--inspect"); !name.empty()) {
        const World& world = simulation.world();
        const Entity entity = world.find(name);
        if (!world.alive(entity)) {
            return report(context, {{"there is no entity \"" + name + "\" after " +
                                         std::to_string(simulation.tick()) + " ticks",
                                     suggest(name, world.names())}});
        }
        result["entity"] = entity_to_json(world, entity);
        if (!context.json) print(context, result["entity"]);
    }
    if (!context.option("--ui").empty()) {
        result["ui"] = simulation.ui().describe(simulation.world());
        if (!context.json) print(context, result["ui"]);
    }
    if (!context.option("--sounds").empty()) {
        result["sounds"] = simulation.audio().describe(simulation.world());
        if (!context.json) print(context, result["sounds"]);
    }
    if (const std::string file = context.option("--capture"); !file.empty()) {
        result["capture"] =
            capture(context, loaded.settings, simulation.world(), simulation.ui(), file, errors);
        if (!errors.empty()) return report(context, errors);
    }
    if (context.json) print(context, result);
    return 0;
}

int run_tests(Context& context) {
    Errors errors = validate_project(context.project);
    const std::string filter = context.arguments.empty() ? "" : context.arguments[0];
    std::vector<std::pair<std::string, std::string>> tests;
    std::vector<std::string> names;
    for (const std::string& path : files_with_suffix(context.project, ".test.lua")) {
        for (const std::string& name : find_tests(context.project, path, errors)) {
            names.push_back(name);
            if (name.find(filter) != std::string::npos) tests.emplace_back(path, name);
        }
    }
    if (!errors.empty()) return report(context, errors);
    if (tests.empty()) {
        return report(context,
                      {{filter.empty() ? "this project has no tests"
                                       : "no test name contains \"" + filter + "\"",
                        filter.empty() ? "add a function named test_... to a .test.lua file"
                                       : suggest(filter, names)}});
    }
    size_t failed = 0;
    Json log = Json::array();
    for (const auto& [path, name] : tests) {
        Errors problems;
        LoadedScene loaded = load(context, 1, problems);
        Simulation simulation(std::move(loaded.world), context.project, loaded.settings, 1);
        simulation.scripts().run_test(
            path, name, [&](Errors& step_errors) { simulation.step(step_errors); },
            simulation.input(), problems);
        for (const std::string& line : simulation.take_log()) {
            log.push_back(name + ": " + line);
            if (!context.json) context.out << name << ": " << line << std::endl;
        }
        if (problems.empty()) continue;
        ++failed;
        for (Error& problem : problems) {
            problem.hint = "in " + name;
            errors.push_back(std::move(problem));
        }
    }
    if (!context.json) {
        context.out << tests.size() - failed << " passed, " << failed << " failed\n";
    }
    return report(context, errors, {{"log", std::move(log)}});
}

}  // namespace kiln
