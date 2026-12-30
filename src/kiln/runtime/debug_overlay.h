#pragma once

#include <functional>
#include <glm/glm.hpp>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "kiln/render/render_scene.h"
#include "kiln/render/renderer.h"
#include "kiln/render/view_options.h"
#include "kiln/scene/project.h"
#include "kiln/sim/input.h"
#include "kiln/ui/ui.h"

namespace kiln {

// Help for a person who watches a game that is being made: where the time of a frame goes, a free
// camera while the game goes on, and parts of the picture that can be turned off. Its keys are the
// view keys of the project.
class DebugOverlay {
public:
    // Whether the GPU can draw only the edges of triangles.
    explicit DebugOverlay(const ProjectSettings& settings = {}, bool has_wires = true);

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
    const ViewOptions& view() const { return view_; }

private:
    // Two columns of text. It is a scene of its own, so that the game does not notice it.
    struct Panel {
        explicit Panel(UiAnchor anchor);
        void add(const std::string& name, const std::string& value);
        // Shows the lines that were added since the last time.
        void finish();
        void draw(RenderScene& scene, Ui& ui, Errors& errors) const;

        World world;
        Entity names;
        Entity values;
        std::string new_names;
        std::string new_values;
    };

    // Whether a key for this went down since the last frame.
    bool went_down(const Input& input, const std::string& name);
    bool* option(const std::string& name);
    std::string state(const std::string& name) const;
    void start_flying(Input& game, const glm::mat4& camera);
    void fly(float seconds);
    void write_statistics(const RenderScene& scene, const std::vector<PassTiming>& passes);
    void write_keys();

    NamesByName keys_;
    std::set<std::string> held_;               // names whose key was down in the last frame
    std::map<std::string, std::string> gone_;  // what cannot be turned on, and why
    ViewOptions view_;
    bool shown_ = false;
    bool flying_ = false;
    bool helps_ = false;
    std::string changed_;     // what was turned on or off just now
    float say_until_ = 0.0f;  // seconds that are left for it

    Input own_input_;
    double smoothing_ = 0.0;  // in seconds
    glm::vec3 position_{0.0f};
    glm::vec2 angles_{0.0f};  // around Y, and up, in radians
    glm::vec2 last_mouse_{0.0f};
    glm::vec2 to_turn_{0.0f};  // that the mouse moved, but the camera has not turned yet
    float speed_ = 5.0f;       // in meters per second

    Panel statistics_{UiAnchor::kTopRight};
    Panel list_{UiAnchor::kTopLeft};
    int frames_ = 0;
    float elapsed_ = 0.0f;
    Times sum_;
};

}  // namespace kiln
