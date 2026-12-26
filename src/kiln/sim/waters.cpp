#include "kiln/sim/waters.h"

#include <cmath>

namespace kiln {

const std::vector<Waters::Surface>& Waters::update(const World& world) {
    const std::vector<Entity> entities = world.with<Water>();
    surfaces_.resize(entities.size());
    for (size_t i = 0; i < entities.size(); ++i) {
        const Water& water = *world.get<Water>(entities[i]);
        Surface& surface = surfaces_[i];
        if (!surface.waves || !(surface.water == water)) {
            surface.waves = std::make_shared<const WaveSet>(make_waves(water));
            surface.water = water;
        }
        surface.place = water_place(world.world_matrix(entities[i]));
    }
    return surfaces_;
}

std::optional<WaterPoint> Waters::at(const World& world, glm::vec3 point) {
    std::optional<WaterPoint> found;
    for (const Surface& surface : update(world)) {
        const glm::vec3 local(glm::inverse(surface.place) * glm::vec4(point, 1.0f));
        if (std::abs(local.x) > 0.5f * surface.water.width ||
            std::abs(local.z) > 0.5f * surface.water.length) {
            continue;
        }
        WaterPoint here = waves_at(surface.water, *surface.waves, {local.x, local.z}, world.time());
        here.height += surface.place[3].y;
        here.normal = glm::mat3(surface.place) * here.normal;
        // Under a bridge with a canal, the river counts.
        const auto away = [&](float height) { return std::abs(height - point.y); };
        if (!found || away(here.height) < away(found->height)) found = here;
    }
    return found;
}

}  // namespace kiln
