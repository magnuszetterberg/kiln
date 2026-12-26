#include "kiln/sim/simulation.h"

#include <utility>

namespace kiln {

Simulation::Simulation(std::unique_ptr<World> world, const std::filesystem::path& root,
                       const ProjectSettings& settings, uint32_t seed)
    : root_(root),
      world_(std::move(world)),
      input_(settings.actions),
      physics_(*world_, root),
      animations_(*world_, root),
      particles_(*world_),
      audio_(root, settings.audio_groups),
      scripts_(*world_, physics_, animations_, particles_, audio_, input_, root, seed),
      ui_(settings.width, settings.height, root),
      dt_(1.0f / static_cast<float>(settings.tick_rate)) {}

void Simulation::step(Errors& errors) {
    world_->keep_transforms();
    input_.begin_tick();
    audio_.advance(*world_, dt_);
    scripts_.update(tick_, dt_, errors);
    for (const Entity button : ui_.update(*world_, input_, errors)) scripts_.click(button, errors);
    for (const Animations::Event& event : animations_.update(dt_, errors)) {
        scripts_.animate(event, errors);
    }
    for (const Contact& contact : physics_.step(dt_)) scripts_.collide(contact, errors);
    particles_.update(dt_);
    audio_.update(*world_, errors);
    input_.end_tick();
    ++tick_;
    world_->set_time(static_cast<double>(tick_) * static_cast<double>(dt_));
    if (const std::string scene = scripts_.take_scene_request(); !scene.empty()) {
        change_scene(scene, errors);
    }
}

void Simulation::change_scene(const std::string& path, Errors& errors) {
    for (const Entity entity : world_->entities()) world_->destroy(entity);
    SceneLoader(root_).load(*world_, root_ / path, errors);
}

std::vector<std::string> Simulation::take_log() {
    std::vector<std::string> lines = scripts_.take_log();
    for (std::string& line : audio_.take_messages()) lines.push_back(std::move(line));
    for (std::string& line : physics_.take_messages()) lines.push_back(std::move(line));
    return lines;
}

}  // namespace kiln
