#include "kiln/cli/cli.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <istream>
#include <map>
#include <ostream>
#include <sstream>

#include "kiln/core/text.h"
#include "kiln/render/image_io.h"
#include "kiln/render/renderer.h"
#include "kiln/scene/project.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

struct Context {
    std::vector<std::string> arguments;
    std::map<std::string, std::string> options;
    fs::path project = ".";
    bool json = false;
    std::istream& in;
    std::ostream& out;
    std::ostream& err;
};

struct Command {
    std::string name;
    std::string usage;
    std::string doc;
    size_t min_arguments;
    size_t max_arguments;
    std::function<int(Context&)> run;
    std::vector<std::string> options = {};
};

const std::vector<Command>& commands();

int report(Context& context, const Errors& errors) {
    if (context.json) {
        Json list = Json::array();
        for (const Error& error : errors) {
            Json entry = Json::object();
            if (!error.file.empty()) entry["file"] = error.file;
            if (error.line > 0) entry["line"] = error.line;
            entry["message"] = error.message;
            if (!error.hint.empty()) entry["hint"] = error.hint;
            list.push_back(std::move(entry));
        }
        context.out << Json{{"ok", errors.empty()}, {"errors", std::move(list)}}.dump() << "\n";
        return errors.empty() ? 0 : 1;
    }
    for (const Error& error : errors) {
        if (!error.file.empty()) {
            context.err << error.file;
            if (error.line > 0) context.err << ":" << error.line;
            context.err << ": ";
        }
        context.err << "error: " << error.message;
        if (!error.hint.empty()) context.err << " (" << error.hint << ")";
        context.err << "\n";
    }
    return errors.empty() ? 0 : 1;
}

void print(Context& context, const Json& value) {
    context.out << (context.json ? value.dump() + "\n" : format_json(value));
}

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
            {"mesh", {{"source", "cube"}, {"material", "materials/clay.material.json"}}}}}}}};
    for (const auto& [path, content] : {std::pair{root / kProjectFile, &project},
                                        std::pair{root / "materials/clay.material.json", &material},
                                        std::pair{root / "scenes/main.scene.json", &scene}}) {
        if (auto error = write_file(path, format_json(*content))) return report(context, {*error});
    }
    if (context.json) return report(context, {});
    context.out << "created " << root.generic_string() << "\n";
    return 0;
}

int run_validate(Context& context) {
    const Errors errors = validate_project(context.project);
    if (errors.empty() && !context.json) context.out << "ok\n";
    return report(context, errors);
}

int run_inspect(Context& context) {
    Errors errors;
    std::vector<std::string> arguments = context.arguments;
    std::string scene;
    if (!arguments.empty() && arguments[0].ends_with(kSceneSuffix)) {
        scene = arguments[0];
        arguments.erase(arguments.begin());
    } else {
        scene = load_project(context.project, errors).main_scene;
    }
    if (!errors.empty()) return report(context, errors);
    const auto world = load_scene(context.project, context.project / scene, errors);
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
    const ComponentType* type = find_component_type(arguments[1]);
    if (type == nullptr) {
        return report(context, {{"there is no component \"" + arguments[1] + "\"",
                                 suggest(arguments[1], component_names())}});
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

// Parses "1280x720".
bool parse_size(const std::string& text, uint32_t& width, uint32_t& height) {
    const char* end = text.data() + text.size();
    const auto first = std::from_chars(text.data(), end, width);
    if (first.ec != std::errc() || first.ptr == end || *first.ptr != 'x') return false;
    const auto second = std::from_chars(first.ptr + 1, end, height);
    return second.ec == std::errc() && second.ptr == end;
}

int run_capture(Context& context) {
    Errors errors;
    const ProjectSettings settings = load_project(context.project, errors);
    if (!errors.empty()) return report(context, errors);
    const std::string scene_path =
        context.arguments.size() > 1 ? context.arguments[1] : settings.main_scene;
    uint32_t width = static_cast<uint32_t>(settings.width);
    uint32_t height = static_cast<uint32_t>(settings.height);
    if (context.options.contains("--size") &&
        !parse_size(context.options["--size"], width, height)) {
        return report(context, {{"invalid size \"" + context.options["--size"] + "\"",
                                 "write it as WIDTHxHEIGHT, for example 640x360"}});
    }
    const std::string target =
        context.options.contains("--target") ? context.options["--target"] : "final";

    const auto world = load_scene(context.project, context.project / scene_path, errors);
    if (!errors.empty()) return report(context, errors);
    const RenderScene scene = extract_render_scene(*world, context.project, errors);
    if (!errors.empty()) return report(context, errors);

    const auto device = GpuDevice::create({context.options["--gpu"], false});
    if (!device.ok()) return report(context, {device.error()});
    const auto renderer = Renderer::create(*device.value(), width, height);
    if (!renderer.ok()) return report(context, {renderer.error()});
    renderer.value()->render(scene);
    const Result<Image> image = renderer.value()->capture(target);
    if (!image.ok()) return report(context, {image.error()});
    if (auto error = write_image(context.arguments[0], image.value())) {
        return report(context, {*error});
    }
    if (!context.json) return 0;
    Json passes = Json::object();
    for (const PassTiming& timing : renderer.value()->timings()) {
        passes[timing.pass] = {{"gpu_ms", number_to_json(timing.gpu_ms)}};
    }
    print(context, {{"ok", true},
                    {"file", context.arguments[0]},
                    {"gpu", device.value()->info().name},
                    {"passes", std::move(passes)}});
    return 0;
}

int run_format(Context& context) {
    Errors errors;
    for (const std::string& argument : context.arguments) {
        const fs::path path = context.project / argument;
        Json content;
        Errors problems;
        if (argument.ends_with(kSceneSuffix)) {
            content = scene_to_json(*load_scene(context.project, path, problems));
        } else if (argument.ends_with(kMaterialSuffix)) {
            const Material material = load_material(path, problems);
            content = write_struct(material_type(), &material);
        } else if (path.filename() == kProjectFile) {
            const ProjectSettings settings = load_project(path.parent_path(), problems);
            content = write_struct(project_type(), &settings);
        } else {
            problems.push_back({"unknown file type",
                                "supported: project.json, *.scene.json, *.material.json",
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
    const Json scene = {
        {"doc", "Entities by unique name, stored in a .scene.json file"},
        {"fields",
         {{"entities",
           {{"type", "object"},
            {"required", true},
            {"doc",
             "Each entity is an object of components, plus an optional \"parent\" name"}}}}}};
    print(context, {{"components", std::move(components)},
                    {"formats",
                     {{"project", struct_schema(project_type())},
                      {"scene", scene},
                      {"material", struct_schema(material_type())}}},
                    {"commands", std::move(command_list)}});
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
        {"new", "kiln new <folder>", "Create a project with a small example scene", 1, 1, run_new},
        {"validate", "kiln validate", "Check the project, its scenes, and its materials", 0, 0,
         run_validate},
        {"inspect", "kiln inspect [scene] [entity] [component]",
         "List entities, or print one entity or component. Uses the main scene by default", 0, 3,
         run_inspect},
        {"capture",
         "kiln capture <file.png|file.exr> [scene] [--target <name>] [--size <WxH>] [--gpu <name>]",
         "Render a scene without a window. Targets: final, hdr, albedo, normal, depth",
         1,
         2,
         run_capture,
         {"--target", "--size", "--gpu"}},
        {"format", "kiln format <file>...", "Rewrite files in Kiln's canonical layout", 1, SIZE_MAX,
         run_format},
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
