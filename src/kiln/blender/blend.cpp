#include "kiln/blender/blend.h"

#include <algorithm>
#include <chrono>

#include "blender/import.h"
#include "kiln/core/text.h"
#include "kiln/platform/folders.h"
#include "kiln/platform/process.h"

namespace kiln {
namespace fs = std::filesystem;

namespace {

// A folder for the script and its result, which goes away with this.
struct WorkFolder {
    fs::path path;
    WorkFolder() {
        // A new one, because a script from someone else's folder must not run.
        auto number = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int tries = 0; tries < 100 && path.empty(); ++tries, ++number) {
            std::error_code error;
            const fs::path folder =
                fs::temp_directory_path(error) / ("kiln_import_" + std::to_string(number));
            if (!error && fs::create_directory(folder, error)) path = folder;
        }
    }
    ~WorkFolder() {
        std::error_code error;
        if (!path.empty()) fs::remove_all(path, error);
    }
    WorkFolder(const WorkFolder&) = delete;
    WorkFolder& operator=(const WorkFolder&) = delete;
};

fs::path find_blender() {
    const fs::path folder = installed_programs_folder();
    std::vector<fs::path> found;
    std::error_code error;
    if (!folder.empty()) {
        for (const auto& version : fs::directory_iterator(folder / "Blender Foundation", error)) {
            const fs::path program = version.path() / (std::string("blender") + program_suffix());
            std::error_code missing;
            if (fs::exists(program, missing)) found.push_back(program);
        }
    }
    return found.empty() ? fs::path("blender") : *std::max_element(found.begin(), found.end());
}

// The last lines of what Blender printed, where the reason is.
std::string end_of(const fs::path& file) {
    const auto text = read_file(file);
    if (!text.ok()) return "";
    const std::string& all = text.value();
    const size_t start = all.size() > 1500 ? all.find('\n', all.size() - 1500) : 0;
    return start == std::string::npos ? "" : all.substr(start);
}

}  // namespace

Result<ImportedBlend> import_blend(const fs::path& file, const fs::path& project,
                                   const std::string& name, const BlendOptions& options) {
    std::error_code problem;
    if (!fs::is_regular_file(file, problem))
        return Error{"there is no such file", "", file.string()};
    const WorkFolder work;
    if (work.path.empty()) return Error{"cannot make a folder for temporary files"};
    const fs::path script = work.path / "import.py";
    const std::string text(reinterpret_cast<const char*>(k_blender_script),
                           sizeof(k_blender_script));
    if (const auto error = write_file(script, text)) return *error;
    const fs::path result = work.path / "result.json";
    const fs::path output = work.path / "output.txt";
    const fs::path blender = options.blender.empty() ? find_blender() : options.blender;
    const auto code =
        run_program(blender,
                    {"--background", "--factory-startup", "--disable-autoexec",
                     fs::absolute(file).string(), "--python-exit-code", "3", "--python",
                     script.string(), "--", fs::absolute(project).string(), name, result.string(),
                     std::to_string(options.largest_image)},
                    output);
    // Some systems only notice a missing program after they started another process for it.
    if (!code.ok() || code.value() == 127) {
        return Error{"cannot start Blender, which reads .blend files",
                     "install Blender 4.2 or later, or name the program with --blender",
                     blender.string()};
    }
    const auto written = read_file(result);
    if (code.value() != 0 || !written.ok()) {
        return Error{"Blender could not convert this file:\n" + end_of(output), "", file.string()};
    }
    const Json content = Json::parse(written.value(), nullptr, false);
    if (content.is_discarded()) return Error{"Blender wrote a broken result", "", file.string()};
    if (content.contains("error")) {
        return Error{content["error"].get<std::string>(), "", file.string()};
    }
    ImportedBlend imported{content["scene"], {}};
    for (const Json& note : content["notes"]) imported.notes.push_back(note.get<std::string>());
    return imported;
}

}  // namespace kiln
