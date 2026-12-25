#include "kiln/sim/simulation.h"

#include <utility>

namespace kiln {

Simulation::Simulation(std::unique_ptr<World> world, const std::filesystem::path& root,
                       const ProjectSettings& settings, uint32_t seed)
    : world_(std::move(world)),
      physics_(*world_),
      scripts_(*world_, physics_, input_, root, seed),
      ui_(settings.width, settings.height),
      dt_(1.0f / static_cast<float>(settings.tick_rate)) {}

void Simulation::step(Errors& errors) {
    scripts_.update(tick_, dt_, errors);
    for (const Entity button : ui_.update(*world_, input_, errors)) scripts_.click(button, errors);
    for (const auto& [a, b] : physics_.step(dt_)) scripts_.collide(a, b, errors);
    input_.end_tick();
    ++tick_;
}

}  // namespace kiln
