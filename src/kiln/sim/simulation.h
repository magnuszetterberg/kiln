#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "kiln/audio/audio.h"
#include "kiln/core/result.h"
#include "kiln/scene/project.h"
#include "kiln/scene/world.h"
#include "kiln/sim/animations.h"
#include "kiln/sim/input.h"
#include "kiln/sim/particles.h"
#include "kiln/sim/physics.h"
#include "kiln/sim/scripts.h"
#include "kiln/ui/ui.h"

namespace kiln {

// A running scene. The same inputs always lead to the same state.
class Simulation {
public:
    Simulation(std::unique_ptr<World> world, const std::filesystem::path& root,
               const ProjectSettings& settings, uint32_t seed);

    // Advances by one fixed tick: scripts, then clicks, then animations and their events, then
    // physics and collisions, then particles and audio. A scene that a script asked for is loaded
    // at the end.
    void step(Errors& errors);

    World& world() { return *world_; }
    Input& input() { return input_; }
    Scripts& scripts() { return scripts_; }
    Ui& ui() { return ui_; }
    const Audio& audio() const { return audio_; }
    // What scripts logged, and problems that did not stop the game, since the last call.
    std::vector<std::string> take_log();
    uint64_t tick() const { return tick_; }

private:
    void change_scene(const std::string& path, Errors& errors);

    std::filesystem::path root_;
    std::unique_ptr<World> world_;
    Input input_;
    Physics physics_;
    Animations animations_;
    ParticleSystem particles_;
    Audio audio_;
    Scripts scripts_;
    Ui ui_;
    float dt_;
    uint64_t tick_ = 0;
};

}  // namespace kiln
