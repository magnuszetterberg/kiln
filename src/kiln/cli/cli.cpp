#include "kiln/cli/cli.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <istream>
#include <ostream>
#include <sstream>

#include "kiln/assets/clip.h"
#include "kiln/assets/levels.h"
#include "kiln/assets/model.h"
#include "kiln/assets/terrain.h"
#include "kiln/audio/effects.h"
#include "kiln/cli/command.h"
#include "kiln/core/text.h"
#include "kiln/runtime/session.h"
#include "kiln/scene/project.h"
#include "kiln/sim/scripts.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

const std::vector<Command>& commands();

// What an agent that opens the project later has to know.
constexpr const char* kGuide = R"(# A game made with Kiln

Kiln games are text files, worked on with one command, `kiln`. There is no editor.

* `kiln schema` prints every component, file format, command, and script function. Read it first
* `kiln validate` checks all files. `kiln test` runs `tests/*.test.lua`. Do both after every change
* `kiln run` plays the game in a window. `kiln run --headless --listen &` keeps it running without one, and `kiln send "step 60" "show box"` gives it commands
* `kiln capture shot.png --size 640x360` makes a picture. Use tests and `kiln inspect` where they can answer the question
* `kiln export <folder>` makes a program for players

## Rules

* Write a test for every rule of the game
* Make meshes only with [Sculta](https://github.com/wrong-nebula/sculta) 0.5.1. Export `.glb`, and keep the Sculta script next to it
)";

constexpr const char* kScript =
    R"(-- Turns the entity around. Runs on every tick, 60 times per second.
speed = 45  -- degrees per second

function update(dt)
    entity.transform.rotation = entity.transform.rotation + vec3(0, speed * dt, 0)
end
)";

constexpr const char* kTest = R"(function test_the_box_turns()
    step(60)
    expect(math.abs(world.find("box").transform.rotation.y - 45) < 0.1)
end
)";

int run_new(Context& context) {
    const fs::path root = context.arguments[0];
    if (fs::exists(root / kProjectFile)) {
        return report(context, {{"a project already exists here", "choose another folder",
                                 (root / kProjectFile).generic_string()}});
    }
    std::string name = fs::absolute(root).lexically_normal().filename().string();
    if (name.empty()) name = "game";
    const Json project = {{"name", name}, {"main_scene", "scenes/main.scene.json"}};
    const Json material = {{"base_color", {0.8, 0.3, 0.1}}};
    const Json scene = {
        {"entities",
         {{"camera",
           {{"transform", {{"position", {0, 2, 5}}, {"rotation", {-15, 0, 0}}}},
            {"camera", Json::object()}}},
          {"sky", {{"environment", {{"color", {0.4, 0.55, 0.8}}, {"intensity", 0.5}}}}},
          {"sun", {{"transform", {{"rotation", {-50, 30, 0}}}}, {"light", {{"intensity", 2}}}}},
          {"ground", {{"transform", {{"scale", {10, 1, 10}}}}, {"mesh", {{"source", "plane"}}}}},
          {"box",
           {{"transform", {{"position", {0, 0.5, 0}}}},
            {"mesh", {{"source", "cube"}, {"material", "materials/clay.material.json"}}},
            {"script", {{"source", "scripts/turn.lua"}}}}}}}};
    const std::pair<const char*, std::string> files[] = {
        {kProjectFile, format_json(project)},
        {"AGENTS.md", kGuide},
        {"materials/clay.material.json", format_json(material)},
        {"scenes/main.scene.json", format_json(scene)},
        {"scripts/turn.lua", kScript},
        {"tests/turn.test.lua", kTest}};
    for (const auto& [path, content] : files) {
        // Notes that are already there may be worth more than these.
        if (fs::exists(root / path)) continue;
        if (auto error = write_file(root / path, content)) return report(context, {*error});
    }
    if (context.json) return report(context, {});
    context.out << "created " << root.generic_string() << "\n";
    return 0;
}

int run_validate(Context& context) {
    Errors errors = validate_project(context.project);
    for (const std::string& path : files_with_suffix(context.project, ".lua")) {
        check_script(context.project, path, errors);
    }
    if (errors.empty() && !context.json) context.out << "ok\n";
    return report(context, errors);
}

// Size, triangles, and materials of a mesh file.
int inspect_model(Context& context, const std::string& path) {
    const Result<Model> loaded = load_project_model(context.project, path);
    if (!loaded.ok()) return report(context, {loaded.error()});
    const Model& model = loaded.value();
    glm::vec3 low(INFINITY);
    glm::vec3 high(-INFINITY);
    Json parts = Json::array();
    for (const Model::Part& part : model.parts) {
        for (const Vertex& vertex : part.geometry->vertices) {
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
        const TexturedMaterial& material = model.materials[part.material];
        Json entry = {
            {"triangles", part.geometry->indices.size() / 3},
            {"material", write_struct(material_type(), static_cast<const Material*>(&material))}};
        const char* names[] = {"base_color", "metallic_roughness", "normal", "emissive"};
        for (size_t i = 0; i < material.textures.size(); ++i) {
            if (const auto& image = material.textures[i]) {
                entry["images"][names[i]] =
                    std::to_string(image->width) + "x" + std::to_string(image->height);
            }
        }
        Geometry simpler = *part.geometry;
        add_levels(simpler);
        entry["levels"] = Json::array();
        for (const Geometry::Level& level : simpler.levels) {
            entry["levels"].push_back(
                {{"triangles", level.indices.size() / 3}, {"error", number_to_json(level.error)}});
        }
        parts.push_back(std::move(entry));
    }
    if (const Terrain* terrain = model.terrain.get()) {
        const size_t squares = size_t{terrain->points - 1} * (terrain->points - 1);
        const auto [least, most] =
            std::minmax_element(terrain->heights.begin(), terrain->heights.end());
        const float unit = terrain->size.y / 65535.0f;
        low = {-0.5f * terrain->size.x, static_cast<float>(*least) * unit, -0.5f * terrain->size.z};
        high = {0.5f * terrain->size.x, static_cast<float>(*most) * unit, 0.5f * terrain->size.z};
        const Material plain;
        parts.push_back(
            {{"triangles", squares * 2}, {"material", write_struct(material_type(), &plain)}});
    }
    const auto list = [](glm::vec3 v) {
        return Json::array({number_to_json(v.x), number_to_json(v.y), number_to_json(v.z)});
    };
    Json result = {{"min", list(low)}, {"max", list(high)}, {"parts", std::move(parts)}};
    for (const auto& [name, rest] : model.shapes()) {
        result["blend_shapes"][name] = number_to_json(rest);
    }
    if (model.skeleton != nullptr) {
        result["bones"] = model.skeleton->names();
        result["animations"] = Json::object();
        for (const auto& animation : model.animations) {
            result["animations"][animation->name] = {
                {"seconds", number_to_json(animation->length)}};
        }
    }
    print(context, result);
    return 0;
}

// Length and loudness of a sound file. The parts tell what a filter or a reverb has done.
int inspect_clip(Context& context, const std::string& path) {
    const auto clip = load_clip(context.project / path);
    if (!clip.ok()) return report(context, {clip.error()});
    ClipReader reader(clip.value());
    std::vector<float> samples(size_t{4096} * clip.value()->channels);
    float peak = 0.0f;
    double energy = 0.0;
    constexpr float kLowNotes = 250.0f;
    constexpr float kHighNotes = 4000.0f;
    Filter low;
    Filter high;
    low.set_frequency(kLowNotes);
    high.set_frequency(kHighNotes);
    glm::dvec3 parts(0.0);  // low, middle, and high notes
    uint64_t count = 0;
    while (const size_t frames = reader.read(samples.data(), 4096)) {
        for (size_t i = 0; i < frames * clip.value()->channels; ++i) {
            peak = std::max(peak, std::abs(samples[i]));
            energy += static_cast<double>(samples[i] * samples[i]);
            ++count;
        }
        const uint32_t channels = clip.value()->channels;
        for (size_t i = 0; i < frames; ++i) {
            const glm::vec2 value(samples[i * channels], samples[(i + 1) * channels - 1]);
            const Filter::Parts rest = low.process(value);
            const Filter::Parts split = high.process(rest.above);
            parts += 0.5 * glm::dvec3(glm::dot(rest.below, rest.below),
                                      glm::dot(split.below, split.below),
                                      glm::dot(split.above, split.above));
        }
    }
    const double average = std::sqrt(energy / static_cast<double>(std::max<uint64_t>(count, 1)));
    parts = glm::sqrt(parts / static_cast<double>(std::max<uint64_t>(clip.value()->frames, 1)));
    print(context, {{"seconds", number_to_json(static_cast<float>(clip.value()->seconds()))},
                    {"channels", clip.value()->channels},
                    {"peak", number_to_json(peak)},
                    {"average", number_to_json(static_cast<float>(average))},
                    {"below_250_hz", number_to_json(static_cast<float>(parts.x))},
                    {"250_to_4000_hz", number_to_json(static_cast<float>(parts.y))},
                    {"above_4000_hz", number_to_json(static_cast<float>(parts.z))}});
    return 0;
}

// The component types for the scenes of this project. A scene can also be looked at without a
// project, or while project.json has mistakes, unless that lists extensions.
ComponentTypes component_types_of(const Context& context, Errors& errors) {
    if (!fs::is_regular_file(context.project / kProjectFile)) return nullptr;
    Errors problems;
    const ProjectSettings settings = load_project(context.project, problems);
    if (settings.extensions.empty()) return nullptr;
    errors.insert(errors.end(), problems.begin(), problems.end());
    return settings.component_types();
}

int run_inspect(Context& context) {
    if (!context.arguments.empty() && is_model_file(context.arguments[0])) {
        return inspect_model(context, context.arguments[0]);
    }
    if (!context.arguments.empty() && is_clip_file(context.arguments[0])) {
        return inspect_clip(context, context.arguments[0]);
    }
    Errors errors;
    std::vector<std::string> arguments = context.arguments;
    std::string scene;
    if (!arguments.empty() &&
        (arguments[0].ends_with(kSceneSuffix) || arguments[0].ends_with(kPrefabSuffix))) {
        scene = arguments[0];
        arguments.erase(arguments.begin());
    } else {
        scene = load_project(context.project, errors).main_scene;
    }
    if (!errors.empty()) return report(context, errors);
    const ComponentTypes types = component_types_of(context, errors);
    if (!errors.empty()) return report(context, errors);
    const auto world = load_scene(context.project, context.project / scene, errors, types);
    if (!errors.empty()) return report(context, errors);

    if (arguments.empty()) {
        Json list = Json::object();
        for (const Entity entity : world->entities()) {
            Json names = Json::array();
            const Json components = entity_to_json(*world, entity);
            for (const auto& item : components.items()) names.push_back(item.key());
            list[world->name(entity)] = std::move(names);
        }
        if (context.json) {
            print(context, list);
            return 0;
        }
        for (const auto& item : list.items()) {
            context.out << item.key() << ":";
            for (const Json& name : item.value()) context.out << " " << name.get<std::string>();
            context.out << "\n";
        }
        return 0;
    }
    const Entity entity = world->find(arguments[0]);
    if (!world->alive(entity)) {
        return report(context, {{"there is no entity \"" + arguments[0] + "\"",
                                 suggest(arguments[0], world->names()), scene}});
    }
    if (arguments.size() == 1) {
        print(context, entity_to_json(*world, entity));
        return 0;
    }
    const ComponentType* type = world->find_component_type(arguments[1]);
    if (type == nullptr) {
        return report(context, {{"there is no component \"" + arguments[1] + "\"",
                                 suggest(arguments[1], world->component_names())}});
    }
    const void* data = world->get(*type, entity);
    if (data == nullptr) {
        return report(context,
                      {{"\"" + arguments[0] + "\" has no " + arguments[1] + " component",
                        "run `kiln inspect " + arguments[0] + "` to see what it has", scene}});
    }
    // Unlike scene files, this shows defaults too, so the answer is complete.
    Json fields = Json::object();
    for (const Field& field : type->layout.fields) fields[field.name] = field.write(data);
    print(context, fields);
    return 0;
}

int run_format(Context& context) {
    Errors errors;
    for (const std::string& argument : context.arguments) {
        const fs::path path = context.project / argument;
        Json content;
        Errors problems;
        // A prefab file has the same layout as a scene.
        if (argument.ends_with(kSceneSuffix) || argument.ends_with(kPrefabSuffix)) {
            const ComponentTypes types = component_types_of(context, problems);
            content = scene_to_json(*load_scene(context.project, path, problems, types));
        } else if (argument.ends_with(kMaterialSuffix)) {
            const Material material = load_material(path, problems);
            content = write_struct(material_type(), &material);
        } else if (path.filename() == kProjectFile) {
            const ProjectSettings settings = load_project(path.parent_path(), problems);
            content = write_struct(project_type(), &settings);
        } else {
            problems.push_back(
                {"unknown file type",
                 "supported: project.json, *.scene.json, *.prefab.json, *.material.json",
                 path.generic_string()});
        }
        // A file with problems is left alone, because rewriting it could lose data.
        if (problems.empty()) {
            if (auto error = write_file(path, format_json(content))) problems.push_back(*error);
        }
        errors.insert(errors.end(), problems.begin(), problems.end());
    }
    return report(context, errors);
}

int run_schema(Context& context) {
    Json components = Json::object();
    for (const ComponentType& type : component_types()) {
        components[type.layout.name] = struct_schema(type.layout);
    }
    Json command_list = Json::object();
    for (const Command& command : commands()) {
        command_list[command.name] = {{"usage", command.usage}, {"doc", command.doc}};
    }
    for (const auto& [usage, doc] : Session::commands()) {
        command_list["send"]["commands"][usage] = doc;
    }
    const Json scene = {
        {"doc", "Entities by unique name, stored in a .scene.json file"},
        {"fields",
         {{"entities",
           {{"type", "object"},
            {"required", true},
            {"doc",
             "Each entity is an object of components, plus an optional \"parent\" name. With "
             "\"prefab\": \"file.prefab.json\", it starts as a copy of that file's entities, "
             "and its components only list what is different"}}}}}};
    const Json prefab = {
        {"doc",
         "Entities to copy into scenes, stored in a .prefab.json file. Same layout as a scene, but "
         "only one entity has no parent. That one gets the name of the copy, and the others "
         "become \"copy/name\""}};
    const Json copies = {
        {"doc", "Places for a mesh, stored in a .copies.json file and used by \"copies\" of mesh"},
        {"fields",
         {{"copies",
           {{"type", "array"},
            {"required", true},
            {"doc",
             "One [x, y, z, turn, size] for each copy, in the space of the entity. Turn is in "
             "degrees around Y. Turn and size may be left out"}}}}}};
    Json result = {{"components", std::move(components)},
                   {"formats",
                    {{"project", struct_schema(project_type())},
                     {"scene", scene},
                     {"prefab", prefab},
                     {"copies", copies},
                     {"material", struct_schema(material_type())},
                     {"extension", struct_schema(extension_file_type())},
                     {"terrain", struct_schema(terrain_type())},
                     {"rig_bone", struct_schema(rig_bone_type())},
                     {"animation", struct_schema(animation_type())},
                     {"animation_bone", struct_schema(bone_change_type())}}},
                   {"scripting", scripting_schema()},
                   {"commands", std::move(command_list)}};
    // Only in a project that has some, so that the reference stays about Kiln itself.
    Errors errors;
    if (fs::is_regular_file(context.project / kProjectFile)) {
        const ProjectSettings settings = load_project(context.project, errors);
        if (settings.loaded_extensions != nullptr) {
            result["extensions"] = settings.loaded_extensions->schema();
        }
    }
    print(context, result);
    // The rest is still useful to whoever repairs the project.
    for (const Error& error : errors) context.err << to_string(error) << "\n";
    return 0;
}

int run_batch(Context& context) {
    int failures = 0;
    std::string line;
    for (int number = 1; std::getline(context.in, line); ++number) {
        std::istringstream words(line);
        std::vector<std::string> arguments;
        for (std::string word; words >> std::quoted(word);) arguments.push_back(word);
        if (arguments.empty()) continue;
        if (arguments[0] == "batch") {
            report(context,
                   {{"batch cannot run inside batch", "remove this line", "stdin", number}});
            ++failures;
            continue;
        }
        arguments.insert(arguments.end(), {"--project", context.project.string()});
        if (context.json) arguments.emplace_back("--json");
        if (run_cli(arguments, context.in, context.out, context.err) != 0) ++failures;
    }
    return failures == 0 ? 0 : 1;
}

const std::vector<Command>& commands() {
    static const std::vector<Command> list = {
        {"new", "kiln new <folder>",
         "Create a project with a small example: a scene, a script, a test, and AGENTS.md with the "
         "most important commands",
         1, 1, run_new},
        {"validate", "kiln validate", "Check every file of the project", 0, 0, run_validate},
        {"inspect", "kiln inspect [scene|mesh file|sound file] [entity] [component]",
         "List entities, or print one entity or component. Uses the main scene by default. "
         "Given a mesh file instead, print its size, triangles, and materials, and the simpler "
         "versions that are drawn from far away, with how many meters they are off. Given a sound "
         "file, print its length and loudness, also of the notes below 250 Hz, above 4000 Hz, and "
         "between them",
         0, 3, run_inspect},
        {"capture",
         "kiln capture <file.png|file.exr> [scene] [--target <name>] [--size <WxH>] "
         "[--crop <x,y,width,height>] [--gpu <name>]",
         "Render a scene without a window. Targets: final, hdr, albedo, normal, occlusion, "
         "velocity, depth, and the shadow maps shadow_0, shadow_1, and so on. --crop saves only a "
         "part, such as the bounds that `run --ui` prints",
         1,
         2,
         run_capture,
         {"--target", "--size", "--crop", "--gpu"}},
        {"run",
         "kiln run [scene] [--headless] [--listen] [--ros] [--frames <n>] [--input <file>] [--seed "
         "<n>] "
         "[--inspect <entity>] [--ui] [--sounds] [--record <file.wav>] [--film <file.y4m>] "
         "[--capture <file>] "
         "[--target <name>] [--size <WxH>] [--crop <x,y,width,height>] [--gpu <name>]",
         "Play a scene in a window until it is closed. With --headless, simulate --frames ticks "
         "(default 60) without a window as fast as possible. --input names a file with lines like "
         "\"30 press left\", \"40 mouse 640 360\", or \"50 click play_button\". Afterwards, "
         "--inspect prints an entity, --ui lists visible UI with text and bounds, --sounds lists "
         "sounds with their state and volume, and --capture saves an image. --record saves "
         "everything that was heard, and --film every tick as a picture of an uncompressed video, "
         "which can be a named pipe to a program such as ffmpeg. With --listen, the game takes "
         "commands from `kiln send`, and "
         "changed scenes, prefabs, and scripts are loaded while it runs. Together with --headless, "
         "it stands still between commands. With --ros, the game is a ROS 2 node, and with "
         "--headless it then runs in real time until it is stopped",
         0,
         1,
         run_game,
         {"--headless", "--listen", "--ros", "--ui", "--sounds", "--record", "--film", "--frames",
          "--input", "--seed", "--inspect", "--capture", "--target", "--size", "--crop", "--gpu"}},
        {"send", "kiln send [command]...",
         "Give commands to a game that was started with --listen. Put each in quotes, for example "
         "kiln send \"step 60\" \"show player\". Without any, reads one per line from standard "
         "input",
         0, SIZE_MAX, run_send},
        {"benchmark",
         "kiln benchmark [scene] [--frames <n>] [--input <file>] [--size <WxH>] [--gpu <name>] "
         "[--budget <ms>] [--baseline <file>] [--threshold <percent>] [--timeline <file.csv>]",
         "Play a scene without a window and measure the milliseconds that its frames cost, by "
         "default over 300 frames. Fails if the slowest 5% are over --budget, on the CPU or the "
         "GPU. --baseline keeps the first result in a file, and fails if later ones are slower by "
         "more than --threshold, which is 25 by default. --timeline writes a line for every frame, "
         "from "
         "the very first, with its times, triangles, and memory, to find single slow frames",
         0,
         1,
         run_benchmark_command,
         {"--frames", "--input", "--size", "--gpu", "--budget", "--baseline", "--threshold",
          "--timeline"}},
        {"test", "kiln test [name]",
         "Run the test_* functions in every .test.lua file, or only those whose name contains the "
         "given text",
         0, 1, run_tests},
        {"format", "kiln format <file>...", "Rewrite files in Kiln's canonical layout", 1, SIZE_MAX,
         run_format},
        {"import",
         "kiln import <robot.urdf|scene.blend> <prefab or scene> [--fixed] [--detailed] "
         "[--images <pixels>] [--blender <program>]",
         "Turn a file of another program into one for Kiln, and print what is different. A URDF "
         "file becomes the prefab of a robot, with its meshes and colors. Links become bodies, and "
         "joints get motors as strong as their effort limit. With --fixed, the base does not move. "
         "A Blender file becomes a scene, with its meshes, materials, images, lights, and camera. "
         "This needs Blender 4.2 or later. Images that Kiln can read are copied, and mixtures of "
         "several become new ones of at most --images pixels in width, 2048 by default. With "
         "--detailed, it is 4096, and painted surfaces get images of their own, which takes "
         "longer. Use --blender if the program is not found by itself",
         2,
         2,
         run_import,
         {"--fixed", "--detailed", "--images", "--blender"}},
        {"export",
         "kiln export <folder> [--player <file>]",
         "Make a folder that can be given to players: a program with the name of the game, and the "
         "files that it needs. It works on the platform where Kiln was built. For another one, "
         "name the kiln_player program that was built there",
         1,
         1,
         run_export,
         {"--player"}},
        {"schema", "kiln schema", "Print all components, file formats, and commands as JSON", 0, 0,
         run_schema},
        {"batch", "kiln batch", "Run one command per line from standard input", 0, 0, run_batch},
    };
    return list;
}

void print_help(std::ostream& out) {
    out << "usage: kiln <command> [--project <folder>] [--json]\n\n";
    for (const Command& command : commands()) {
        out << "  " << command.usage << "\n      " << command.doc << "\n";
    }
}

}  // namespace

int run_cli(const std::vector<std::string>& arguments, std::istream& in, std::ostream& out,
            std::ostream& err) {
    Context context{{}, {}, ".", false, in, out, err};
    bool help = false;
    Errors errors;
    for (size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--json") {
            context.json = true;
        } else if (argument == "--help" || argument == "-h") {
            help = true;
        } else if (argument == "--project") {
            if (i + 1 == arguments.size()) {
                errors.push_back({"--project needs a folder", "write --project <folder>"});
            } else {
                context.project = arguments[++i];
            }
        } else if (argument == "--headless" || argument == "--listen" || argument == "--ros" ||
                   argument == "--ui" || argument == "--sounds" || argument == "--fixed" ||
                   argument == "--detailed") {
            context.options[argument] = "true";
        } else if (argument.starts_with("--")) {
            // Which options are valid depends on the command, so that is checked below.
            const bool has_value = i + 1 < arguments.size();
            context.options[argument] = has_value ? arguments[++i] : "";
        } else {
            context.arguments.push_back(argument);
        }
    }
    if (!errors.empty()) return report(context, errors);
    if (context.arguments.empty()) {
        print_help(help ? out : err);
        return help ? 0 : 1;
    }

    const std::string name = context.arguments[0];
    context.arguments.erase(context.arguments.begin());
    std::vector<std::string> names;
    for (const Command& command : commands()) {
        names.push_back(command.name);
        if (command.name != name) continue;
        if (help) {
            out << "usage: " << command.usage << "\n" << command.doc << "\n";
            return 0;
        }
        for (const auto& [option, value] : context.options) {
            std::vector<std::string> valid = command.options;
            const bool known = std::find(valid.begin(), valid.end(), option) != valid.end();
            valid.insert(valid.end(), {"--project", "--json", "--help"});
            if (!known) {
                errors.push_back({"unknown option " + option, suggest(option, valid)});
            } else if (value.empty()) {
                errors.push_back({option + " needs a value", "usage: " + command.usage});
            }
        }
        if (!errors.empty()) return report(context, errors);
        const size_t count = context.arguments.size();
        if (count < command.min_arguments || count > command.max_arguments) {
            return report(context, {{"wrong number of arguments", "usage: " + command.usage}});
        }
        return command.run(context);
    }
    return report(context, {{"there is no command \"" + name + "\"", suggest(name, names)}});
}

}  // namespace kiln
