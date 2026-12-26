#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/scene/project.h"
#include "kiln/sim/simulation.h"

namespace kiln {

// Makes a running game a ROS 2 node: it sends the time, the places of entities, and what the ros_*
// components measure, and takes commands. Everything happens on the thread that calls it.
class RosNode {
public:
    virtual ~RosNode() = default;

    // Fails if Kiln was built without KILN_ENABLE_ROS2. The simulation must outlive the node.
    static Result<std::unique_ptr<RosNode>> open(std::filesystem::path root,
                                                 const ProjectSettings& settings, std::string gpu,
                                                 Simulation& simulation);

    // Handles what others ask for, and waits at most this long if there is nothing. May step or
    // restart the simulation.
    virtual void serve(std::chrono::microseconds wait, Errors& errors) = 0;

    // Whether time only passes when somebody asks for a step.
    virtual bool paused() const = 0;
    virtual bool quit() const = 0;

    // Advances the simulation by one tick, and sends what has changed.
    virtual void step(Errors& errors) = 0;

    // Problems that did not stop the game, since the last call.
    virtual std::vector<std::string> take_messages() = 0;
};

// Runs without a window, in real time, until somebody stops it, a script ends the game or fails, or
// this many ticks have passed. 0 stands for no limit.
void run_with_ros(RosNode& node, Simulation& simulation, int tick_rate, uint32_t max_ticks,
                  const std::function<void(const std::string&)>& log, Errors& errors);

}  // namespace kiln
