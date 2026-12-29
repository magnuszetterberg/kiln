#include <algorithm>
#include <array>
#include <fstream>
#include <ostream>
#include <string_view>

#include "kiln/assets/clip.h"
#include "kiln/assets/model.h"
#include "kiln/cli/command.h"
#include "kiln/core/text.h"
#include "kiln/platform/dynamic_library.h"
#include "kiln/platform/folders.h"
#include "kiln/platform/process.h"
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

constexpr const char* kMac = "macos";

// The system that a player is for, as in .extension.json files.
std::string platform_of(const fs::path& player) {
    if (player.extension() == ".exe") return "windows_x64";
    std::array<char, 4> start{};
    std::ifstream(player, std::ios::binary).read(start.data(), start.size());
    // Of programs for macOS, for one processor and for several.
    const std::string_view magic(start.data(), start.size());
    const bool mac = magic == "\xcf\xfa\xed\xfe" || magic == "\xca\xfe\xba\xbe";
    return mac ? kMac : "linux_x64";
}

// Where the files of an exported game go. macOS wants them in the folders of an app.
struct Layout {
    fs::path program;
    fs::path resources;
    fs::path app;  // empty on other systems
};

Layout layout_of(const fs::path& target, const std::string& name, const fs::path& player,
                 const std::string& platform) {
    if (platform != kMac) return {target / (name + player.extension().string()), target, {}};
    const fs::path app = target / (name + ".app");
    return {app / "Contents/MacOS" / name, app / "Contents/Resources", app};
}

std::string escape_xml(const std::string& text) {
    std::string escaped;
    for (const char letter : text) {
        if (letter == '&') {
            escaped += "&amp;";
        } else if (letter == '<') {
            escaped += "&lt;";
        } else {
            escaped += letter;
        }
    }
    return escaped;
}

// Tells macOS what kind of app this is.
std::string app_description(const std::string& title, const std::string& name) {
    const std::pair<const char*, std::string> values[] = {
        {"CFBundleExecutable", name},
        {"CFBundleIdentifier", "kiln.game." + name},
        {"CFBundleInfoDictionaryVersion", "6.0"},
        {"CFBundleName", escape_xml(title)},
        {"CFBundlePackageType", "APPL"},
        {"CFBundleShortVersionString", "1.0"},
        {"CFBundleVersion", "1"},
        {"LSApplicationCategoryType", "public.app-category.games"},
        {"LSMinimumSystemVersion", "14.0"},
        {"NSPrincipalClass", "NSApplication"}};
    std::string text = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
)";
    for (const auto& [key, value] : values) {
        text += std::string("\t<key>") + key + "</key>\n\t<string>" + value + "</string>\n";
    }
    return text + "\t<key>NSHighResolutionCapable</key>\n\t<true/>\n</dict>\n</plist>\n";
}

// MoltenVK is next to the player in packages. Whoever builds Kiln has it from Homebrew.
fs::path find_molten_vk(const fs::path& player) {
    for (const fs::path& folder :
         {player.parent_path(), fs::path("/opt/homebrew/lib"), fs::path("/usr/local/lib")}) {
        if (fs::is_regular_file(folder / kMoltenVk)) return folder / kMoltenVk;
    }
    return {};
}

// Macs with Apple's processors only start signed programs, and this one just got new files. This
// signature names nobody, so macOS still warns players who download the game.
std::optional<Error> sign_app(const fs::path& app) {
    const fs::path log = app.parent_path() / "codesign.log";
    const Result<int> code =
        run_program("/usr/bin/codesign", {"--force", "--deep", "--sign", "-", app.string()}, log);
    const Result<std::string> reason = read_file(log);
    std::error_code ignored;
    fs::remove(log, ignored);
    if (!code.ok()) return code.error();
    if (code.value() == 0) return std::nullopt;
    return Error{"cannot sign this app: " + (reason.ok() ? reason.value() : "unknown reason"),
                 "check that the player was built for macOS", app.generic_string()};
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
    const std::string platform = platform_of(player);
    std::vector<std::string> libraries;
    for (const auto& [path, values] : settings.extensions) {
        const Result<std::string> library = extension_library(context.project, path, platform);
        if (library.ok()) {
            libraries.push_back(library.value());
        } else {
            errors.push_back(library.error());
        }
    }
    const fs::path molten_vk = platform == kMac ? find_molten_vk(player) : fs::path();
    if (platform == kMac && molten_vk.empty()) {
        errors.push_back({std::string("cannot find ") + kMoltenVk,
                          "copy it next to the player, or run `brew install molten-vk`"});
    }
    if (!errors.empty()) return report(context, errors);

    const std::string name = file_name_of(settings.name);
    const Layout layout = layout_of(target, name, player, platform);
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
    copy(player, layout.program);
    if (!molten_vk.empty()) copy(molten_vk, layout.app / "Contents/Frameworks" / kMoltenVk);
    const fs::path licenses = player.parent_path() / "licenses.txt";
    if (fs::exists(licenses)) copy(licenses, layout.resources / "licenses.txt");
    for (const std::string& path : files_with_suffix(context.project, "")) {
        if (errors.empty() && belongs_to_game(path)) {
            copy(context.project / path, layout.resources / kGameFolder / path);
        }
    }
    for (const std::string& path : libraries) {
        if (errors.empty()) copy(context.project / path, layout.resources / kGameFolder / path);
    }
    if (errors.empty() && !layout.app.empty()) {
        if (auto error = write_file(layout.app / "Contents/Info.plist",
                                    app_description(settings.name, name))) {
            errors.push_back(*error);
        }
        ++count;
        // Only macOS has the program for this. Without it, the signature of the player stays.
        if (errors.empty() && std::string_view(extension_platform()) == kMac) {
            if (auto error = sign_app(layout.app)) errors.push_back(*error);
        }
    }
    if (!errors.empty()) return report(context, errors);
    const fs::path result = layout.app.empty() ? layout.program : layout.app;
    const uintmax_t megabytes = (bytes + 500'000) / 1'000'000;
    if (context.json) {
        print(context, {{"ok", true},
                        {"program", result.generic_string()},
                        {"files", count},
                        {"megabytes", megabytes}});
    } else {
        context.out << "wrote " << result.generic_string() << " and " << count - 1
                    << " other files, " << megabytes << " MB\n";
    }
    return 0;
}

}  // namespace kiln
