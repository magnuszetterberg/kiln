#include "kiln/runtime/player.h"

#include <cctype>
#include <charconv>
#include <memory>
#include <ostream>

#include "kiln/core/text.h"
#include "kiln/runtime/window_loop.h"
#include "kiln/scene/project.h"
#include "kiln/sim/simulation.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

struct PlayerOptions {
    bool headless = false;
    uint32_t frames = 0;  // 0 plays until the game ends
    std::string gpu;
};

bool parse(const std::vector<std::string>& arguments, PlayerOptions& options) {
    for (size_t i = 0; i < arguments.size(); ++i) {
        const bool has_value = i + 1 < arguments.size();
        if (arguments[i] == "--headless") {
            options.headless = true;
        } else if (arguments[i] == "--gpu" && has_value) {
            options.gpu = arguments[++i];
        } else if (arguments[i] == "--frames" && has_value) {
            const std::string& text = arguments[++i];
            const char* end = text.data() + text.size();
            const auto result = std::from_chars(text.data(), end, options.frames);
            if (result.ec != std::errc() || result.ptr != end) return false;
        } else {
            return false;
        }
    }
    return true;
}

}  // namespace

std::string file_name_of(const std::string& game) {
    std::string name;
    for (const char letter : game) {
        const auto byte = static_cast<unsigned char>(letter);
        if (byte < 128 && std::isalnum(byte) != 0) {
            name += static_cast<char>(std::tolower(byte));
        } else if (!name.empty() && name.back() != '-') {
            name += '-';
        }
    }
    while (!name.empty() && name.back() == '-') name.pop_back();
    return name.empty() ? "game" : name;
}

int run_player(const std::vector<std::string>& arguments, const fs::path& game,
               const fs::path& saves, std::ostream& out, std::ostream& err) {
    PlayerOptions options;
    if (!parse(arguments, options)) {
        err << "usage: [--gpu <name>] [--headless] [--frames <n>]\n";
        return 1;
    }
    Errors errors;
    const auto finish = [&] {
        for (const Error& error : errors) err << to_string(error) << "\n";
        return errors.empty() ? 0 : 1;
    };
    const ProjectSettings settings = load_project(game, errors);
    if (!errors.empty()) return finish();
    auto world = load_scene(game, game / settings.main_scene, errors, settings.component_types());
    if (!errors.empty()) return finish();

    Simulation simulation(std::move(world), game, settings, 1);
    const auto log = [&](const std::string& line) { out << line << std::endl; };
    if (options.headless) {
        while (errors.empty() && !simulation.scripts().quit() &&
               (options.frames == 0 || simulation.tick() < options.frames)) {
            simulation.step(errors);
            for (const std::string& line : simulation.take_log()) log(line);
        }
        return finish();
    }
    WindowOptions window;
    window.gpu = options.gpu;
    window.max_ticks = options.frames;
    window.debug = settings.view_keys_in_export;
    if (!saves.empty()) window.save_file = saves / file_name_of(settings.name) / "save.json";
    run_in_window(simulation, settings, game, window, log, errors);
    return finish();
}

}  // namespace kiln
