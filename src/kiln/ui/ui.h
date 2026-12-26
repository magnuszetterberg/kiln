#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/scene/world.h"
#include "kiln/sim/input.h"
#include "kiln/ui/editing.h"
#include "kiln/ui/glyph_atlas.h"

namespace kiln {

// In pixels, from the top left corner of the screen.
struct UiRect {
    glm::vec2 position{0.0f};
    glm::vec2 size{0.0f};

    bool contains(glm::vec2 point) const {
        return point.x >= position.x && point.y >= position.y && point.x < position.x + size.x &&
               point.y < position.y + size.y;
    }
};

// The part that two rectangles share, which may be empty.
UiRect overlap(const UiRect& a, const UiRect& b);

struct UiElement {
    Entity entity;
    UiRect rect;
    UiRect clip;  // only this part of the screen shows it
};

// Something the player has done, for scripts.
struct UiEvent {
    enum class Kind { kSelect, kChange, kSubmit, kClick };

    // The Lua function to call.
    const char* callback() const;
    bool operator==(const UiEvent&) const = default;

    Kind kind;
    Entity element;
};

// Matches the Quad struct in ui.vert.
struct UiQuad {
    glm::vec4 rect;      // x, y, width, height in pixels
    glm::vec4 color;     // linear RGB and opacity
    glm::vec2 atlas;     // top left corner in the glyph atlas
    float radius;        // of the corners, in pixels
    float kind;          // one of the constants below
    float turn = 0.0f;   // around the middle, in radians
    float image = 0.0f;  // which image, for quads that show one
    glm::vec2 unused{0.0f};
    glm::vec4 clip{0.0f, 0.0f, 1e6f, 1e6f};  // left, top, right, and bottom

    static constexpr float kBox = 0.0f;
    static constexpr float kGlyph = 1.0f;
    static constexpr float kImage = 2.0f;
};

// Places and draws entities that have a ui component, and lets players use them.
class Ui {
public:
    // Sizes in the ui component are pixels at this screen size, and scale with the real one.
    // The root is the folder that font files are relative to.
    Ui(int design_width, int design_height, std::filesystem::path root = {});

    void set_screen(glm::vec2 size) { screen_ = size; }
    glm::vec2 screen() const { return screen_; }

    // Visible elements, back to front.
    std::vector<UiElement> layout(const World& world);
    // Images are numbered as in this list, which may be about to get longer.
    std::vector<UiQuad> draw(const World& world, std::vector<std::string>& images, Errors& errors);
    const GlyphAtlas& atlas() const { return atlas_; }
    // Texts show this wherever they have the name in curly brackets, but not what players type.
    void set_number(const std::string& name, std::string value) {
        numbers_[name] = std::move(value);
    }

    // Reacts to the mouse, keys, and gamepads of this tick.
    std::vector<UiEvent> update(World& world, const Input& input, Errors& errors);
    bool typing() const { return typing_ != Entity{}; }

    // Name, text, and bounds in design pixels of every visible element.
    Json describe(const World& world);

private:
    struct Line {
        std::u32string characters;
        float width = 0.0f;
    };
    using Children = std::map<uint32_t, std::vector<Entity>>;

    float scale() const;
    size_t font(const Text& text);
    // Where the parent of a box is on the screen, or nothing if it is behind the camera.
    std::optional<glm::vec2> project(const World& world, Entity parent) const;
    // Moves the selection with the arrow keys and gamepads.
    void navigate(World& world, const Input& input, const std::vector<UiElement>& elements,
                  std::vector<UiEvent>& events);
    void use_mouse(World& world, const Input& input, const std::vector<UiElement>& elements,
                   std::vector<UiEvent>& events);
    void click(World& world, Entity entity, std::vector<UiEvent>& events);
    // Scrolls until an element can be seen.
    void reveal(World& world, const std::vector<UiElement>& elements, Entity entity) const;
    // How much room the children of a box need.
    glm::vec2 measure_children(const World& world, const Children& children, Entity entity,
                               glm::vec2 inner);
    Text with_numbers(const Text& text) const;
    int text_size(const Text& text) const;
    float advance(const Text& text, char32_t previous, char32_t character);
    std::vector<Line> break_lines(const Text& text, float max_width);
    glm::vec2 measure(const World& world, const Children& children, Entity entity,
                      glm::vec2 available);
    void place(const World& world, const Children& children, Entity entity, const UiRect& rect,
               const UiRect& clip, std::vector<UiElement>& out);
    void draw_controls(const World& world, const UiElement& element, std::vector<UiQuad>& out);
    void draw_text_input(const Text& text, const TextInput& input, const World& world,
                         Entity entity, const UiRect& area, std::vector<UiQuad>& out);
    // A radius above 0 gives the letters soft edges.
    void draw_text(const Text& text, const UiRect& area, glm::vec3 color, float opacity, int radius,
                   std::vector<UiQuad>& out);

    glm::vec2 design_;
    glm::vec2 screen_;
    GlyphAtlas atlas_;
    std::filesystem::path root_;
    std::map<std::string, size_t> fonts_;
    // About the pictures, which are not known at first.
    std::map<std::string, std::string> numbers_ = {{"left_ms", "-"},
                                                   {"left_triangles", "-"},
                                                   {"right_ms", "-"},
                                                   {"right_triangles", "-"},
                                                   {"fps", "-"}};
    Errors font_errors_;
    Entity hovered_;
    Entity pressed_;
    Entity selected_;
    Entity typing_;
    LineEditor editor_;
    Repeat repeat_;
    std::map<Entity, float> scroll_limits_;  // the largest offset of each, in design pixels
    glm::vec2 last_mouse_{-1.0f};
    // Which way each stick pointed in the last tick.
    std::array<glm::ivec2, kMaxGamepads> sticks_{};
};

}  // namespace kiln
