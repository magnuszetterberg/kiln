#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/scene/project.h"
#include "kiln/sim/simulation.h"

namespace kiln {

class RosNode;
class Session;

struct WindowOptions {
    std::string gpu;
    // Stop after this many ticks. 0 runs until the window is closed.
    uint32_t max_ticks = 0;
    // Where saved.set keeps its values. Empty stands for save.json in the project.
    std::filesystem::path save_file;
    // Whether all view keys work, and not only the one for the full screen.
    bool debug = false;
    // Takes commands while the game runs. May be null.
    Session* session = nullptr;
    // Shares the game with ROS 2. May be null.
    RosNode* ros = nullptr;
};

// Plays the game in a window, in real time, until it is closed or a script fails.
void run_in_window(Simulation& simulation, const ProjectSettings& settings,
                   const std::filesystem::path& root, const WindowOptions& options,
                   const std::function<void(const std::string&)>& log, Errors& errors);

}  // namespace kiln
