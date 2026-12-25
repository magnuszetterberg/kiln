#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <map>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/scene/world.h"
#include "kiln/sim/input.h"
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

struct UiElement {
    Entity entity;
    UiRect rect;
};

// Matches the Quad struct in ui.vert.
struct UiQuad {
    glm::vec4 rect;   // x, y, width, height in pixels
    glm::vec4 color;  // linear RGB and opacity
    glm::vec2 atlas;  // top left corner in the glyph atlas
    float radius;     // of the corners, in pixels
    float is_glyph;   // 1 for letters, 0 for boxes
};

// Places, draws, and handles clicks on entities that have a ui component.
class Ui {
public:
    // Sizes in the ui component are pixels at this screen size, and scale with the real one.
    Ui(int design_width, int design_height);

    void set_screen(glm::vec2 size) { screen_ = size; }

    // Visible elements, back to front.
    std::vector<UiElement> layout(const World& world);
    std::vector<UiQuad> draw(const World& world);
    const GlyphAtlas& atlas() const { return atlas_; }

    // Returns the buttons clicked during this tick.
    std::vector<Entity> update(const World& world, const Input& input, Errors& errors);

    // Name, text, and bounds in design pixels of every visible element.
    Json describe(const World& world);

private:
    struct Line {
        std::u32string characters;
        float width = 0.0f;
    };
    using Children = std::map<uint32_t, std::vector<Entity>>;

    float scale() const;
    int text_size(const Text& text) const;
    float advance(const Text& text, char32_t previous, char32_t character);
    std::vector<Line> break_lines(const Text& text, float max_width);
    glm::vec2 measure(const World& world, const Children& children, Entity entity,
                      glm::vec2 available);
    void place(const World& world, const Children& children, Entity entity, const UiRect& rect,
               std::vector<UiElement>& out);
    void draw_text(const Text& text, const UiRect& area, std::vector<UiQuad>& out);

    glm::vec2 design_;
    glm::vec2 screen_;
    GlyphAtlas atlas_;
    Entity hovered_;
    Entity pressed_;
};

}  // namespace kiln
