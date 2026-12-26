#pragma once

#include <glm/glm.hpp>
#include <optional>
#include <vector>

#include "kiln/render/render_scene.h"

namespace kiln {

// Answers about a picture without drawing it. Animated meshes count as they were modeled.

struct VisibleEntity {
    Entity entity;
    // In pixels from the top left, cut off at the edges of the screen.
    glm::vec2 low{0.0f};
    glm::vec2 high{0.0f};
    float distance = 0.0f;  // from the camera to the middle
};
// Entities with a mesh in front of the camera, nearest first. Others may still cover them.
std::vector<VisibleEntity> visible_entities(const RenderScene& scene, glm::vec2 screen);

struct PickedEntity {
    Entity entity;
    glm::vec3 point{0.0f};
    float distance = 0.0f;
};
// The first surface behind a pixel.
std::optional<PickedEntity> pick_entity(const RenderScene& scene, glm::vec2 screen,
                                        glm::vec2 pixel);

}  // namespace kiln
