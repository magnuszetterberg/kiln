#include <charconv>
#include <ostream>

#include "kiln/blender/blend.h"
#include "kiln/cli/command.h"
#include "kiln/core/text.h"
#include "kiln/ros/urdf.h"
#include "kiln/scene/project.h"

namespace kiln {
namespace fs = std::filesystem;

namespace {

struct Imported {
    Json content;
    std::vector<std::string> notes;
};

// Creates the folders of a file in the project too.
void write(Context& context, const std::string& path, const Json& content, Errors& errors) {
    std::error_code problem;
    fs::create_directories((context.project / path).parent_path(), problem);
    if (const auto error = write_file(context.project / path, format_json(content))) {
        errors.push_back(*error);
    }
}

Imported import_robot(Context& context, const std::string& name, Errors& errors) {
    const Result<ImportedRobot> imported =
        import_urdf(context.arguments[0], name, !context.option("--fixed").empty());
    if (!imported.ok()) {
        errors.push_back(imported.error());
        return {};
    }
    const ImportedRobot& robot = imported.value();
    for (const auto& [path, source] : robot.files) {
        std::error_code problem;
        fs::create_directories((context.project / path).parent_path(), problem);
        fs::copy_file(source, context.project / path, fs::copy_options::overwrite_existing,
                      problem);
        if (problem) {
            errors.push_back(
                {"cannot copy this file: " + problem.message(), "", source.generic_string()});
        }
    }
    for (const auto& [path, content] : robot.materials) write(context, path, content, errors);
    return {robot.prefab, robot.notes};
}

Imported import_blender_scene(Context& context, const std::string& name, Errors& errors) {
    BlendOptions options;
    options.blender = context.option("--blender");
    options.detailed = !context.option("--detailed").empty();
    const std::string pixels = context.option("--images", options.detailed ? "4096" : "2048");
    const char* const end = pixels.data() + pixels.size();
    const auto parsed = std::from_chars(pixels.data(), end, options.largest_image);
    if (parsed.ec != std::errc() || parsed.ptr != end || options.largest_image < 16 ||
        options.largest_image > 8192) {
        errors.push_back(
            {"--images must be a number from 16 to 8192", "for example --images 1024"});
        return {};
    }
    const auto imported = import_blend(context.arguments[0], context.project, name, options);
    if (!imported.ok()) {
        errors.push_back(imported.error());
        return {};
    }
    return {imported.value().scene, imported.value().notes};
}

}  // namespace

int run_import(Context& context) {
    const std::string target = context.arguments[1];
    const bool is_blender = fs::path(context.arguments[0]).extension() == ".blend";
    const std::string kind = is_blender ? "scene" : "prefab";
    const std::string suffix(is_blender ? kSceneSuffix : kPrefabSuffix);
    if (!target.ends_with(suffix)) {
        return report(
            context, {{"the target must be a " + kind,
                       "for example " + kind + "s/" + (is_blender ? "street" : "robot") + suffix}});
    }
    if (fs::exists(context.project / target)) {
        return report(context,
                      {{"this file already exists", "choose another name, or delete it", target}});
    }
    Errors errors;
    const ProjectSettings settings = load_project(context.project, errors);
    if (!errors.empty()) return report(context, errors);
    const std::string name = fs::path(target).stem().stem().generic_string();
    const Imported imported = is_blender ? import_blender_scene(context, name, errors)
                                         : import_robot(context, name, errors);
    if (!errors.empty()) return report(context, errors);
    write(context, target, imported.content, errors);
    if (!errors.empty()) return report(context, errors);
    // Finds mistakes that only show in the project, and writes the usual layout.
    const auto world =
        load_scene(context.project, context.project / target, errors, settings.component_types());
    if (!errors.empty()) return report(context, errors);
    write(context, target, scene_to_json(*world), errors);
    if (!errors.empty()) return report(context, errors);

    if (context.json) {
        print(context, {{"ok", true}, {kind, target}, {"notes", imported.notes}});
    } else {
        context.out << "wrote " << target << "\n";
        for (const std::string& note : imported.notes) context.out << "note: " << note << "\n";
    }
    return 0;
}

}  // namespace kiln
