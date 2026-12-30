#pragma once

#include "kiln/render/render_scene.h"

namespace kiln {

// What a person who looks at a game has turned on or off, to see what it does or what it costs.
struct ViewOptions {
    bool shadows = true;
    bool ambient_occlusion = true;
    bool textures = true;  // otherwise, everything is of the same gray
    bool wireframe = false;
    bool reflections = true;
    bool bounced_light = true;
    bool operator==(const ViewOptions&) const = default;
};

// Changes what is about to be drawn. The game does not notice.
void apply_view(RenderScene& scene, const ViewOptions& options);

}  // namespace kiln
