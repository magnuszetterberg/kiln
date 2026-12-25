#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/scene/project.h"
#include "kiln/scene/world.h"
#include "kiln/sim/input.h"
#include "kiln/sim/physics.h"
#include "kiln/sim/scripts.h"
#include "kiln/ui/ui.h"

namespace kiln {

// A running scene. The same inputs always lead to the same state.
class Simulation {
public:
    Simulation(std::unique_ptr<World> world, const std::filesystem::path& root,
               const ProjectSettings& settings, uint32_t seed);

    // Advances by one fixed tick: scripts, then clicks, then physics and collisions.
    void step(Errors& errors);

    World& world() { return *world_; }
    Input& input() { return input_; }
    Scripts& scripts() { return scripts_; }
    Ui& ui() { return ui_; }
    uint64_t tick() const { return tick_; }

private:
    std::unique_ptr<World> world_;
    Input input_;
    Physics physics_;
    Scripts scripts_;
    Ui ui_;
    float dt_;
    uint64_t tick_ = 0;
};

}  // namespace kiln
