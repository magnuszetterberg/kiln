#pragma once

#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <vector>

#include "kiln/assets/waves.h"
#include "kiln/scene/world.h"

namespace kiln {

// The surface of every water in a world, for scripts and for things that float.
class Waters {
public:
    struct Surface {
        glm::mat4 place;  // of the middle of the water
        Water water;
        std::shared_ptr<const WaveSet> waves;
    };
    // Waves are made again only when the water changes.
    const std::vector<Surface>& update(const World& world);
    // The surface above or below a point, in the world. Nothing where there is no water. If there
    // are several above each other, the nearest one.
    std::optional<WaterPoint> at(const World& world, glm::vec3 point);

private:
    std::vector<Surface> surfaces_;
};

}  // namespace kiln
