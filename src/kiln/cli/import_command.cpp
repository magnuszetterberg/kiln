#include <ostream>

#include "kiln/cli/command.h"
#include "kiln/core/text.h"
#include "kiln/ros/urdf.h"
#include "kiln/scene/project.h"

namespace kiln {
namespace fs = std::filesystem;

int run_import(Context& context) {
    const std::string target = context.arguments[1];
    if (!target.ends_with(kPrefabSuffix)) {
        return report(context, {{"the target must be a prefab",
                                 "for example prefabs/robot" + std::string(kPrefabSuffix)}});
    }
    if (fs::exists(context.project / target)) {
        return report(context,
                      {{"this file already exists", "choose another name, or delete it", target}});
    }
    Errors errors;
    const ProjectSettings settings = load_project(context.project, errors);
    if (!errors.empty()) return report(context, errors);
    const std::string name = fs::path(target).stem().stem().generic_string();
    const Result<ImportedRobot> imported =
        import_urdf(context.arguments[0], name, !context.option("--fixed").empty());
    if (!imported.ok()) return report(context, {imported.error()});
    const ImportedRobot& robot = imported.value();

    const auto write = [&](const std::string& path, const Json& content) {
        std::error_code problem;
        fs::create_directories((context.project / path).parent_path(), problem);
        if (const auto error = write_file(context.project / path, format_json(content))) {
            errors.push_back(*error);
        }
    };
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
    for (const auto& [path, content] : robot.materials) write(path, content);
    write(target, robot.prefab);
    if (!errors.empty()) return report(context, errors);
    // Finds mistakes that only show in the project, and writes the usual layout.
    const auto world =
        load_scene(context.project, context.project / target, errors, settings.component_types());
    if (!errors.empty()) return report(context, errors);
    write(target, scene_to_json(*world));
    if (!errors.empty()) return report(context, errors);

    if (context.json) {
        print(context, {{"ok", true}, {"prefab", target}, {"notes", robot.notes}});
    } else {
        context.out << "wrote " << target << "\n";
        for (const std::string& note : robot.notes) context.out << "note: " << note << "\n";
    }
    return 0;
}

}  // namespace kiln
