#include <algorithm>
#include <ostream>

#include "kiln/assets/clip.h"
#include "kiln/assets/model.h"
#include "kiln/cli/command.h"
#include "kiln/core/text.h"
#include "kiln/platform/folders.h"
#include "kiln/runtime/player.h"
#include "kiln/scene/project.h"
#include "kiln/sim/scripts.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

// What a game reads while it runs. Everything else in a project, such as Sculta scripts, tests, and
// the programs that made its files, stays at home.
bool belongs_to_game(const std::string& path) {
    if (path == "save.json" || path.ends_with(".test.lua")) return false;
    if (is_model_file(path) || is_clip_file(path)) return true;
    const std::vector<std::string> endings = {".json", ".lua", ".bin", ".mtl", ".png", ".jpg",
                                              ".jpeg", ".tga", ".bmp", ".hdr", ".ttf", ".otf",
                                              ".glsl",
                                              // Fonts and sounds often may only be passed on
                                              // together with their license.
                                              ".txt"};
    return std::any_of(endings.begin(), endings.end(),
                       [&](const std::string& ending) { return path.ends_with(ending); });
}

}  // namespace

int run_export(Context& context) {
    Errors errors = validate_project(context.project);
    for (const std::string& path : files_with_suffix(context.project, ".lua")) {
        check_script(context.project, path, errors);
    }
    if (!errors.empty()) return report(context, errors);
    const ProjectSettings settings = load_project(context.project, errors);

    const fs::path target = context.arguments[0];
    std::error_code problem;
    if (fs::exists(target) && !fs::is_empty(target, problem)) {
        return report(context, {{"this folder is not empty", "choose a new one, or delete it first",
                                 target.generic_string()}});
    }
    const fs::path inside = fs::relative(fs::weakly_canonical(target), context.project, problem);
    if (!inside.empty() && *inside.begin() != "..") {
        return report(context, {{"the target folder is inside the project",
                                 "choose a folder somewhere else", target.generic_string()}});
    }
    const fs::path default_player =
        program_folder() / (std::string("kiln_player") + program_suffix());
    const fs::path player = context.option("--player", default_player.string());
    if (!fs::is_regular_file(player)) {
        return report(context,
                      {{"there is no player", "build Kiln first, or name one with --player",
                        player.generic_string()}});
    }

    // The player decides for which system this is.
    const std::string platform = player.extension() == ".exe" ? "windows_x64" : "linux_x64";
    std::vector<std::string> libraries;
    for (const auto& [path, values] : settings.extensions) {
        const Result<std::string> library = extension_library(context.project, path, platform);
        if (library.ok()) {
            libraries.push_back(library.value());
        } else {
            errors.push_back(library.error());
        }
    }
    if (!errors.empty()) return report(context, errors);

    const fs::path program = target / (file_name_of(settings.name) + player.extension().string());
    uintmax_t bytes = 0;
    size_t count = 0;
    const auto copy = [&](const fs::path& from, const fs::path& to) {
        fs::create_directories(to.parent_path(), problem);
        if (!problem) fs::copy_file(from, to, problem);
        if (problem) {
            errors.push_back({"cannot copy this file: " + problem.message(),
                              "check the free space and permissions", from.generic_string()});
            return;
        }
        bytes += fs::file_size(to, problem);
        ++count;
    };
    copy(player, program);
    const fs::path licenses = player.parent_path() / "licenses.txt";
    if (fs::exists(licenses)) copy(licenses, target / "licenses.txt");
    for (const std::string& path : files_with_suffix(context.project, "")) {
        if (errors.empty() && belongs_to_game(path)) {
            copy(context.project / path, target / kGameFolder / path);
        }
    }
    for (const std::string& path : libraries) {
        if (errors.empty()) copy(context.project / path, target / kGameFolder / path);
    }
    if (!errors.empty()) return report(context, errors);
    const uintmax_t megabytes = (bytes + 500'000) / 1'000'000;
    if (context.json) {
        print(context, {{"ok", true},
                        {"program", program.generic_string()},
                        {"files", count},
                        {"megabytes", megabytes}});
    } else {
        context.out << "wrote " << program.generic_string() << " and " << count - 1
                    << " other files, " << megabytes << " MB\n";
    }
    return 0;
}

}  // namespace kiln
