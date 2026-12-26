#pragma once

#include <functional>
#include <glm/glm.hpp>
#include <string>
#include <vector>

#include "kiln/render/render_scene.h"
#include "kiln/render/renderer.h"
#include "kiln/sim/input.h"
#include "kiln/ui/ui.h"

namespace kiln {

// Help for a person who watches a game that is being made. F3 shows where the time of a frame
// goes, and F4 lets the person fly around while the game goes on. Exported games do not have it.
class DebugOverlay {
public:
    DebugOverlay();

    // Where keys must go: to the game, or to the free camera.
    Input& input(Input& game) { return flying_ ? own_input_ : game; }
    // Reacts to the keys of this frame. The camera is the one of the game.
    void update(Input& game, const glm::mat4& camera, float seconds);

    struct Times {  // in milliseconds
        double simulate = 0.0;
        double collect = 0.0;
        double render = 0.0;
    };
    // Changes what is about to be drawn, and counts the frame. The timings of the GPU are only
    // asked for now and then, because the answer takes a while.
    void apply(RenderScene& scene, Ui& ui, float seconds, const Times& times,
               const std::function<std::vector<PassTiming>()>& gpu, Errors& errors);

    bool flying() const { return flying_; }

private:
    void fly(float seconds);
    void write(const RenderScene& scene, const std::vector<PassTiming>& passes);

    bool shown_ = false;
    bool flying_ = false;
    bool show_was_down_ = false;
    bool fly_was_down_ = false;
    Input own_input_;
    glm::vec3 position_{0.0f};
    glm::vec2 angles_{0.0f};  // around Y, and up, in radians
    glm::vec2 last_mouse_{0.0f};
    float speed_ = 5.0f;  // in meters per second

    // The panel is a scene of its own, so that the game does not notice it.
    World panel_;
    Entity names_;
    Entity values_;
    int frames_ = 0;
    float elapsed_ = 0.0f;
    Times sum_;
};

}  // namespace kiln
