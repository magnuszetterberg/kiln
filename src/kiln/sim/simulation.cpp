#include "kiln/sim/simulation.h"

#include <utility>

namespace kiln {

Simulation::State::State(std::unique_ptr<World> new_world, const std::filesystem::path& root,
                         const ProjectSettings& settings, uint32_t seed, std::string new_scene)
    : world(std::move(new_world)),
      scene(std::move(new_scene)),
      input(settings.actions),
      physics(*world, root),
      animations(*world, root),
      particles(*world),
      audio(root, settings.audio_groups),
      scripts(*world, physics, animations, particles, audio, input, root, seed),
      ui(settings.width, settings.height, root) {}

Simulation::Simulation(std::unique_ptr<World> world, const std::filesystem::path& root,
                       const ProjectSettings& settings, uint32_t seed, std::string scene)
    : root_(root),
      settings_(settings),
      seed_(seed),
      dt_(1.0f / static_cast<float>(settings.tick_rate)) {
    restart(std::move(world), std::move(scene));
}

void Simulation::restart(std::unique_ptr<World> world, std::string scene) {
    state_ = std::make_unique<State>(std::move(world), root_, settings_, seed_, std::move(scene));
    set_messenger(messenger_);
}

void Simulation::set_messenger(Messenger* messenger) {
    messenger_ = messenger;
    if (messenger != nullptr) messenger->forget();
    state_->scripts.set_messenger(messenger);
}

void Simulation::step(Errors& errors) {
    State& s = *state_;
    s.world->keep_transforms();
    s.input.begin_tick();
    s.input.set_screen(s.ui.screen());
    s.audio.advance(*s.world, dt_);
    s.scripts.update(s.tick, dt_, errors);
    for (const UiEvent& event : s.ui.update(*s.world, s.input, errors)) {
        s.scripts.notify(event.element, event.callback(), errors);
    }
    s.input.set_typing(s.ui.typing());
    std::vector<Animations::Event> events = std::exchange(s.first_events, {});
    for (Animations::Event& event : s.animations.update(dt_, errors)) {
        events.push_back(std::move(event));
    }
    for (const Animations::Event& event : events) s.scripts.animate(event, errors);
    for (const Contact& contact : s.physics.step(dt_)) s.scripts.collide(contact, errors);
    s.particles.update(dt_);
    s.audio.update(*s.world, errors);
    s.input.end_tick();
    ++s.tick;
    s.world->set_time(static_cast<double>(s.tick) * static_cast<double>(dt_));
    if (const std::string scene = s.scripts.take_scene_request(); !scene.empty()) {
        change_scene(scene, errors);
    }
}

void Simulation::change_scene(const std::string& path, Errors& errors) {
    World& world = *state_->world;
    for (const Entity entity : world.entities()) world.destroy(entity);
    state_->scripts.forget_messages();
    state_->scene = path;
    SceneLoader(root_).load(world, root_ / path, errors);
    state_->physics.prepare();
    // The picture of this tick already shows the new scene, so it needs poses.
    state_->first_events = state_->animations.update(0.0f, errors);
}

std::vector<std::string> Simulation::take_log() {
    std::vector<std::string> lines = state_->scripts.take_log();
    for (std::string& line : state_->audio.take_messages()) lines.push_back(std::move(line));
    for (std::string& line : state_->physics.take_messages()) lines.push_back(std::move(line));
    return lines;
}

}  // namespace kiln
