#pragma once

#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/scene/project.h"
#include "kiln/scene/world.h"
#include "kiln/ui/ui.h"

namespace kiln {

// Everything the renderer needs from one frame of the world.
struct RenderScene {
    struct Instance {
        glm::mat4 world{1.0f};
        uint32_t mesh = 0;      // index into builtin_meshes()
        uint32_t material = 0;  // index into materials
        bool casts_shadows = true;
    };
    struct LightSource {
        Light light;
        glm::vec3 position{0.0f};
        glm::vec3 direction{0.0f, 0.0f, -1.0f};
    };

    Camera camera;
    glm::mat4 camera_world{1.0f};
    glm::vec3 environment{0.0f};
    float occlusion_radius = 0.0f;
    std::vector<Instance> instances;
    std::vector<Material> materials;
    std::vector<LightSource> lights;
    std::vector<UiQuad> ui;
    // Holds the letters used by ui. May be null if there are none.
    const GlyphAtlas* glyphs = nullptr;
};

// Draws the UI for a screen of this size. Fails if there is no camera or a material cannot be
// loaded.
RenderScene extract_render_scene(const World& world, const std::filesystem::path& root, Ui& ui,
                                 glm::vec2 screen, Errors& errors);

}  // namespace kiln
