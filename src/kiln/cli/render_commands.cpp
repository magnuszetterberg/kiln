#include <charconv>
#include <chrono>
#include <fstream>
#include <istream>
#include <memory>
#include <ostream>
#include <sstream>
#include <thread>
#include <utility>

#include "kiln/audio/mixer.h"
#include "kiln/cli/command.h"
#include "kiln/core/text.h"
#include "kiln/ros/node.h"
#include "kiln/runtime/benchmark.h"
#include "kiln/runtime/capturer.h"
#include "kiln/runtime/film_recorder.h"
#include "kiln/runtime/session.h"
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

// Saves a picture as --size and --target ask for. Returns details for --json.
Json capture(const Context& context, const ProjectSettings& settings, const World& world, Ui& ui,
             const std::string& file, Errors& errors) {
    Capturer::Request request;
    request.file = file;
    request.target = context.option("--target", "final");
    const std::string size = context.option("--size");
    if (!size.empty() && !parse_size(size, request.width, request.height)) {
        errors.push_back(
            {"invalid size \"" + size + "\"", "write it as WIDTHxHEIGHT, for example 640x360"});
        return {};
    }
    const std::string part = context.option("--crop");
    if (!part.empty() && !parse_crop(part, request.crop)) {
        errors.push_back({"invalid crop \"" + part + "\"",
                          "write it as X,Y,WIDTH,HEIGHT in pixels, for example 100,40,300,200"});
        return {};
    }
    Capturer capturer(context.project, settings, context.option("--gpu"));
    return capturer.capture(world, ui, request, errors);
}

struct LoadedScene {
    ProjectSettings settings;
    std::string scene;
    std::unique_ptr<World> world;
};

LoadedScene load(const Context& context, size_t scene_argument, Errors& errors) {
    LoadedScene loaded;
    loaded.settings = load_project(context.project, errors);
    if (!errors.empty()) return loaded;
    loaded.scene = context.arguments.size() > scene_argument ? context.arguments[scene_argument]
                                                             : loaded.settings.main_scene;
    loaded.world = load_scene(context.project, context.project / loaded.scene, errors,
                              loaded.settings.component_types());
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

InputScript read_input(const Context& context, Errors& errors) {
    const std::string file = context.option("--input");
    if (file.empty()) return {};
    const Result<std::string> text = read_file(file);
    if (text.ok()) return InputScript::parse(text.value(), file, errors);
    errors.push_back(text.error());
    return {};
}

int run_game(Context& context) {
    const bool headless = !context.option("--headless").empty();
    Errors errors;
    uint32_t frames = headless ? 60 : 0;
    uint32_t seed = 1;
    read_number(context, "--frames", frames, errors);
    read_number(context, "--seed", seed, errors);
    for (const char* option : {"--input", "--record", "--film"}) {
        if (!headless && !context.option(option).empty()) {
            errors.push_back(
                {std::string(option) + " only works without a window", "add --headless"});
        }
    }
    const bool listen = !context.option("--listen").empty();
    if (headless && listen) {
        for (const char* option :
             {"--frames", "--input", "--record", "--film", "--inspect", "--capture"}) {
            if (context.option(option).empty()) continue;
            errors.push_back({std::string(option) + " does not work together with --listen",
                              "use `kiln send` for this"});
        }
    }
    const bool ros = !context.option("--ros").empty();
    if (ros) {
        for (const char* option : {"--listen", "--input", "--record", "--film"}) {
            if (context.option(option).empty()) continue;
            errors.push_back({std::string(option) + " does not work together with --ros",
                              "leave one of them out"});
        }
        if (context.option("--frames").empty()) frames = 0;
    }
    const InputScript keys = read_input(context, errors);
    if (!errors.empty()) return report(context, errors);
    LoadedScene loaded = load(context, 0, errors);
    if (!errors.empty()) return report(context, errors);

    Simulation simulation(std::move(loaded.world), context.project, loaded.settings, seed,
                          loaded.scene);
    Json log = Json::array();
    const auto write_log = [&](const std::string& line) {
        if (context.json) {
            log.push_back(line);
        } else {
            context.out << line << std::endl;
        }
    };
    std::unique_ptr<Session> session;
    if (listen) {
        auto opened =
            Session::open(context.project, loaded.settings, context.option("--gpu"), simulation);
        if (!opened.ok()) return report(context, {opened.error()});
        session = std::move(opened.value());
        write_log("ready for `kiln send`");
    }
    std::unique_ptr<RosNode> node;
    if (ros) {
        auto opened =
            RosNode::open(context.project, loaded.settings, context.option("--gpu"), simulation);
        if (!opened.ok()) return report(context, {opened.error()});
        node = std::move(opened.value());
        write_log("the ROS 2 node /kiln is ready");
    }
    const std::string recording = context.option("--record");
    if (headless && listen) {
        // Time only passes when somebody asks for it.
        while (!session->quit()) session->serve(std::chrono::seconds(1));
    } else if (headless && ros) {
        run_with_ros(*node, simulation, loaded.settings.tick_rate, frames, write_log, errors);
    } else if (headless) {
        Mixer mixer;
        std::vector<float> samples;
        std::unique_ptr<FilmRecorder> film;
        if (const std::string file = context.option("--film"); !file.empty()) {
            uint32_t width = static_cast<uint32_t>(loaded.settings.width);
            uint32_t height = static_cast<uint32_t>(loaded.settings.height);
            const std::string size = context.option("--size");
            if (!size.empty() && !parse_size(size, width, height)) {
                return report(context, {{"invalid size \"" + size + "\"",
                                         "write it as WIDTHxHEIGHT, for example 1920x1080"}});
            }
            auto created = FilmRecorder::create(context.project, loaded.settings, file, width,
                                                height, context.option("--gpu"));
            if (!created.ok()) return report(context, {created.error()});
            film = std::move(created.value());
        }
        for (uint32_t frame = 0; frame < frames && errors.empty(); ++frame) {
            keys.apply(simulation.tick(), simulation.input());
            simulation.step(errors);
            for (const std::string& line : simulation.take_log()) write_log(line);
            if (film && errors.empty()) film->add(simulation.world(), simulation.ui(), errors);
            if (simulation.scripts().quit()) frames = frame + 1;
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
                      {context.option("--gpu"), frames, {}, true, session.get(), node.get()},
                      write_log, errors);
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

int run_benchmark_command(Context& context) {
    Errors errors;
    BenchmarkOptions options;
    options.gpu = context.option("--gpu");
    uint32_t threshold = 25;
    double budget = 0.0;
    read_number(context, "--frames", options.frames, errors);
    read_number(context, "--threshold", threshold, errors);
    if (const std::string text = context.option("--budget"); !text.empty()) {
        std::istringstream number(text);
        if (!(number >> budget) || !number.eof() || budget <= 0.0) {
            errors.push_back({"--budget needs a number of milliseconds", "for example 16.6"});
        }
    }
    const InputScript keys = read_input(context, errors);
    LoadedScene loaded = load(context, 0, errors);
    options.width = static_cast<uint32_t>(loaded.settings.width);
    options.height = static_cast<uint32_t>(loaded.settings.height);
    const std::string size = context.option("--size");
    if (!size.empty() && !parse_size(size, options.width, options.height)) {
        errors.push_back(
            {"invalid size \"" + size + "\"", "write it as WIDTHxHEIGHT, for example 1920x1080"});
    }
    if (options.frames == 0) errors.push_back({"--frames must be at least 1"});
    std::ofstream timeline;
    if (const std::string file = context.option("--timeline"); !file.empty()) {
        timeline.open(file);
        if (!timeline) errors.push_back({"cannot write \"" + file + "\"", "check the folder"});
        options.timeline = &timeline;
    }
    if (!errors.empty()) return report(context, errors);

    Simulation simulation(std::move(loaded.world), context.project, loaded.settings, 1,
                          loaded.scene);
    const Json result =
        run_benchmark(simulation, loaded.settings, context.project, keys, options, errors);
    if (!errors.empty()) return report(context, errors);
    print(context, result);
    if (budget > 0.0) check_budget(result, budget, errors);
    if (const std::string file = context.option("--baseline"); !file.empty()) {
        if (!std::filesystem::exists(file)) {
            if (const auto error = write_file(file, result.dump(2) + "\n")) {
                errors.push_back(*error);
            }
        } else if (const Result<JsonDocument> baseline = load_json(file); !baseline.ok()) {
            errors.push_back(baseline.error());
        } else {
            check_baseline(result, baseline.value().root, threshold / 100.0, errors);
        }
    }
    return errors.empty() ? 0 : report(context, errors);
}

int run_send(Context& context) {
    std::string commands = Session::to_lines(context.arguments);
    if (context.arguments.empty()) {
        for (std::string line; std::getline(context.in, line);) commands += line + "\n";
    }
    const std::filesystem::path address = session_address(context.project);
    Result<std::string> reply = ask_local_server(address, commands);
    // It may just have been started.
    for (int i = 0; i < 20 && !reply.ok() && !std::filesystem::exists(address); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        reply = ask_local_server(address, commands);
    }
    if (!reply.ok()) return report(context, {reply.error()});
    bool ok = true;
    std::istringstream lines(reply.value());
    for (std::string line; std::getline(lines, line);) {
        const Json answer = Json::parse(line);
        ok = ok && answer.value("ok", false);
        if (context.json) {
            context.out << line << "\n";
            continue;
        }
        for (const Json& entry : answer.value("log", Json::array())) {
            context.out << entry.get<std::string>() << "\n";
        }
        if (answer.contains("result")) print(context, answer["result"]);
        for (const Json& error : answer.value("errors", Json::array())) {
            context.err << error.get<std::string>() << "\n";
        }
    }
    return ok ? 0 : 1;
}

int run_tests(Context& context) {
    Errors errors = validate_project(context.project);
    Errors known;
    const auto extensions = load_project(context.project, known).loaded_extensions;
    const std::string filter = context.arguments.empty() ? "" : context.arguments[0];
    std::vector<std::pair<std::string, std::string>> tests;
    std::vector<std::string> names;
    for (const std::string& path : files_with_suffix(context.project, ".test.lua")) {
        for (const std::string& name : find_tests(context.project, path, errors, extensions)) {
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
        Simulation simulation(std::move(loaded.world), context.project, loaded.settings, 1,
                              loaded.scene);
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
