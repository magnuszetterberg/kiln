#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "kiln/audio/audio.h"
#include "kiln/core/result.h"
#include "kiln/scene/project.h"
#include "kiln/scene/running_extensions.h"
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
    // Scene is the path of the file that the world came from, and may be empty.
    Simulation(std::unique_ptr<World> world, const std::filesystem::path& root,
               const ProjectSettings& settings, uint32_t seed, std::string scene = "");

    // Advances by one fixed tick: scripts, then clicks, then animations and their events, then
    // physics and collisions, then particles and audio. Extensions have places in between. A scene
    // that a script asked for is loaded at the end.
    void step(Errors& errors);

    // Begins again at tick 0 with another world, as if the game had just been started.
    void restart(std::unique_ptr<World> world, std::string scene);

    World& world() { return *state_->world; }
    Input& input() { return state_->input; }
    Scripts& scripts() { return state_->scripts; }
    Physics& physics() { return state_->physics; }
    Ui& ui() { return state_->ui; }
    // Lets scripts talk to other programs, also after a restart. Pass null before it is destroyed.
    void set_messenger(Messenger* messenger);
    const Audio& audio() const { return state_->audio; }
    // The file of the current scene, relative to the project.
    const std::string& scene() const { return state_->scene; }
    // What scripts logged, and problems that did not stop the game, since the last call.
    std::vector<std::string> take_log();
    uint64_t tick() const { return state_->tick; }

private:
    struct State {
        State(std::unique_ptr<World> new_world, const std::filesystem::path& root,
              const ProjectSettings& settings, uint32_t seed, std::string new_scene);

        std::unique_ptr<World> world;
        std::string scene;
        // Before everything that calls it, so that it ends after them.
        RunningExtensions extensions;
        Input input;
        Physics physics;
        Animations animations;
        ParticleSystem particles;
        Audio audio;
        Scripts scripts;
        Ui ui;
        uint64_t tick = 0;
        double seconds = 0.0;  // less than the ticks took while the game ran in slow motion
        std::vector<Animations::Event> first_events;  // of a scene that was just loaded
    };

    void run_extensions(int32_t place, Errors& errors);
    void change_scene(const std::string& path, Errors& errors);

    std::filesystem::path root_;
    ProjectSettings settings_;
    uint32_t seed_;
    float dt_;
    Messenger* messenger_ = nullptr;
    std::unique_ptr<State> state_;
};

}  // namespace kiln
