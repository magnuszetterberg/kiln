#include "kiln/ui/ui.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

#include "kiln/core/text.h"

namespace kiln {
namespace {

// Where an anchor sits in its parent: 0 is left or top, 1 is right or bottom.
glm::vec2 anchor_point(UiAnchor anchor) {
    const int index = static_cast<int>(anchor);
    return {static_cast<float>(index % 3) * 0.5f, static_cast<float>(index / 3) * 0.5f};
}

// All sizes here are in design pixels.
constexpr float kBarWidth = 6.0f;  // of a scroll component
constexpr float kBarGap = 4.0f;
constexpr float kWheelStep = 60.0f;
constexpr float kRing = 3.0f;  // around a selected element without a button component
constexpr glm::vec2 kSliderSize{200.0f, 20.0f};
constexpr glm::vec2 kToggleSize{44.0f, 24.0f};
constexpr float kTextInputWidth = 240.0f;
constexpr float kNoLimit = std::numeric_limits<float>::max();

// What a player can select. Elements that hold a value need no button component for that.
const Button* control(const World& world, Entity entity) {
    static const Button kDefault;
    const Button* button = world.get<Button>(entity);
    if (button == nullptr &&
        (world.get<Slider>(entity) != nullptr || world.get<Toggle>(entity) != nullptr ||
         world.get<TextInput>(entity) != nullptr)) {
        button = &kDefault;
    }
    return button != nullptr && button->enabled ? button : nullptr;
}

// Returns whether the value has changed.
bool set_value(Slider& slider, float value) {
    if (slider.step > 0.0f) {
        value = slider.min + std::round((value - slider.min) / slider.step) * slider.step;
    }
    value = std::clamp(value, slider.min, std::max(slider.min, slider.max));
    if (value == slider.value) return false;
    slider.value = value;
    return true;
}

// Where the knob is, from 0 at the left end to 1.
float share_of(const Slider& slider) {
    if (slider.max <= slider.min) return 0.0f;
    return std::clamp((slider.value - slider.min) / (slider.max - slider.min), 0.0f, 1.0f);
}

void set_clip(std::vector<UiQuad>& quads, size_t first, const UiRect& clip) {
    for (size_t i = first; i < quads.size(); ++i) {
        quads[i].clip = glm::vec4(clip.position, clip.position + clip.size);
    }
}

UiQuad make_box(glm::vec2 position, glm::vec2 size, glm::vec3 color, float opacity, float radius) {
    return {glm::vec4(position, size), glm::vec4(color, opacity), glm::vec2(0.0f), radius,
            UiQuad::kBox};
}

}  // namespace

UiRect overlap(const UiRect& a, const UiRect& b) {
    const glm::vec2 low = glm::max(a.position, b.position);
    const glm::vec2 high = glm::min(a.position + a.size, b.position + b.size);
    return {low, glm::max(high - low, glm::vec2(0.0f))};
}

const char* UiEvent::callback() const {
    switch (kind) {
        case Kind::kSelect:
            return "on_select";
        case Kind::kChange:
            return "on_change";
        case Kind::kSubmit:
            return "on_submit";
        case Kind::kClick:
            break;
    }
    return "on_click";
}

Ui::Ui(int design_width, int design_height, std::filesystem::path root)
    : design_(static_cast<float>(design_width), static_cast<float>(design_height)),
      screen_(design_),
      root_(std::move(root)) {}

Text Ui::with_numbers(const Text& text) const {
    Text filled = text;
    for (const auto& [name, value] : numbers_) {
        const std::string mark = "{" + name + "}";
        for (size_t at = 0; (at = filled.value.find(mark, at)) != std::string::npos;) {
            filled.value.replace(at, mark.size(), value);
            at += value.size();
        }
    }
    return filled;
}

float Ui::scale() const {
    return std::min(screen_.x / design_.x, screen_.y / design_.y);
}

size_t Ui::font(const Text& text) {
    if (!text.font.empty()) {
        const auto [found, added] = fonts_.try_emplace(text.font, GlyphAtlas::kRegular);
        if (added) {
            const Result<size_t> loaded = atlas_.load_font(root_ / text.font);
            if (loaded.ok()) {
                found->second = loaded.value();
            } else {
                font_errors_.push_back(loaded.error());
            }
        }
        return found->second;
    }
    return text.bold ? GlyphAtlas::kBold : GlyphAtlas::kRegular;
}

std::optional<glm::vec2> Ui::project(const World& world, Entity parent) const {
    const Entity camera = main_camera(world);
    if (!world.alive(camera) || !world.alive(parent)) return std::nullopt;
    const glm::vec3 point = glm::inverse(world.world_matrix(camera)) *
                            glm::vec4(glm::vec3(world.world_matrix(parent)[3]), 1.0f);
    if (point.z > -world.get<Camera>(camera)->near_plane) return std::nullopt;
    const float half_height =
        -point.z * std::tan(glm::radians(world.get<Camera>(camera)->fov) * 0.5f);
    return screen_ * 0.5f + glm::vec2(point.x, -point.y) / half_height * screen_.y * 0.5f;
}

int Ui::text_size(const Text& text) const {
    return std::clamp(static_cast<int>(std::lround(text.size * scale())), 1, GlyphAtlas::kMaxSize);
}

float Ui::advance(const Text& text, char32_t previous, char32_t character) {
    const int size = text_size(text);
    const float kerning =
        previous != 0 ? atlas_.kerning(font(text), size, previous, character) : 0.0f;
    return kerning + atlas_.glyph(font(text), size, character).advance;
}

std::vector<Ui::Line> Ui::break_lines(const Text& text, float max_width) {
    std::vector<Line> lines(1);
    size_t last_space = std::u32string::npos;
    float width_at_space = 0.0f;
    for (size_t offset = 0; offset < text.value.size();) {
        const char32_t character = next_character(text.value, offset);
        if (character == U'\n') {
            lines.emplace_back();
            last_space = std::u32string::npos;
            continue;
        }
        Line* line = &lines.back();
        const char32_t previous = line->characters.empty() ? 0 : line->characters.back();
        const float step = advance(text, previous, character);
        if (line->width + step > max_width && character != U' ' && !line->characters.empty()) {
            // Move the word that does not fit to a new line. A word longer than a line is split.
            std::u32string word;
            if (last_space != std::u32string::npos) {
                word = line->characters.substr(last_space + 1);
                line->characters.resize(last_space);
                line->width = width_at_space;
            }
            lines.emplace_back();
            line = &lines.back();
            for (const char32_t moved : word) {
                line->width +=
                    advance(text, line->characters.empty() ? 0 : line->characters.back(), moved);
                line->characters += moved;
            }
            last_space = std::u32string::npos;
        }
        if (character == U' ') {
            last_space = line->characters.size();
            width_at_space = line->width;
        }
        line->width +=
            advance(text, line->characters.empty() ? 0 : line->characters.back(), character);
        line->characters += character;
    }
    return lines;
}

glm::vec2 Ui::measure_children(const World& world, const Children& children, Entity entity,
                               glm::vec2 inner) {
    glm::vec2 size(0.0f);
    const auto found = children.find(entity.index);
    if (found == children.end()) return size;
    const UiBox& box = *world.get<UiBox>(entity);
    const int along = box.stack == UiStack::kRow ? 0 : 1;
    for (const Entity child : found->second) {
        const UiBox& child_box = *world.get<UiBox>(child);
        const glm::vec2 child_size = measure(world, children, child, inner);
        const glm::vec2 offset = glm::vec2(child_box.x, child_box.y) * scale();
        if (box.stack == UiStack::kNone) {
            size = glm::max(size, child_size + glm::abs(offset));
        } else {
            size[along] +=
                child_size[along] + (child == found->second.front() ? 0.0f : box.gap * scale());
            size[1 - along] = std::max(size[1 - along], child_size[1 - along]);
        }
    }
    return size;
}

glm::vec2 Ui::measure(const World& world, const Children& children, Entity entity,
                      glm::vec2 available) {
    const UiBox& box = *world.get<UiBox>(entity);
    glm::vec2 size = glm::vec2(box.width, box.height) * scale();
    if (box.fill_x) size.x = available.x;
    if (box.fill_y) size.y = available.y;
    if (size.x > 0.0f && size.y > 0.0f) return size;

    glm::vec2 border(2.0f * box.padding * scale());
    if (world.get<Scroll>(entity) != nullptr) border.x += (kBarWidth + kBarGap) * scale();
    glm::vec2 content(0.0f);
    if (world.get<Slider>(entity) != nullptr) content = kSliderSize * scale();
    if (world.get<Toggle>(entity) != nullptr) content = kToggleSize * scale();
    if (const Text* text = world.get<Text>(entity)) {
        const bool one_line = world.get<TextInput>(entity) != nullptr;
        const float max_width = size.x > 0.0f && !one_line ? size.x - border.x : kNoLimit;
        const std::vector<Line> lines =
            break_lines(one_line ? *text : with_numbers(*text), max_width);
        for (const Line& line : lines) content.x = std::max(content.x, std::ceil(line.width));
        if (one_line) content.x = kTextInputWidth * scale();
        content.y = std::ceil(atlas_.metrics(font(*text), text_size(*text)).line_height *
                              static_cast<float>(one_line ? 1 : lines.size()));
    }
    // A child that fills its parent cannot decide the parent's size.
    content = glm::max(content, measure_children(world, children, entity,
                                                 glm::max(size - border, glm::vec2(0.0f))));
    if (size.x <= 0.0f) size.x = content.x + border.x;
    if (size.y <= 0.0f) size.y = content.y + border.y;
    return size;
}

void Ui::place(const World& world, const Children& children, Entity entity, const UiRect& rect,
               const UiRect& clip, std::vector<UiElement>& out) {
    out.push_back({entity, rect, clip});
    const auto found = children.find(entity.index);
    if (found == children.end()) return;
    const UiBox& box = *world.get<UiBox>(entity);
    const float padding = box.padding * scale();
    glm::vec2 origin = rect.position + padding;
    glm::vec2 inner = glm::max(rect.size - 2.0f * padding, glm::vec2(0.0f));
    UiRect inside = clip;
    if (const Scroll* scroll = world.get<Scroll>(entity)) {
        inner.x = std::max(inner.x - (kBarWidth + kBarGap) * scale(), 0.0f);
        const float needed = measure_children(world, children, entity, inner).y;
        const float limit = std::max(needed - inner.y, 0.0f) / scale();
        scroll_limits_[entity] = limit;
        origin.y -= std::min(scroll->offset, limit) * scale();
        inside = overlap(clip, rect);
    }
    const int along = box.stack == UiStack::kRow ? 0 : 1;
    float cursor = 0.0f;
    for (const Entity child : found->second) {
        const UiBox& child_box = *world.get<UiBox>(child);
        const glm::vec2 size = measure(world, children, child, inner);
        glm::vec2 position = origin + anchor_point(child_box.anchor) * (inner - size);
        if (box.stack != UiStack::kNone) {
            position[along] = origin[along] + cursor;
            cursor += size[along] + box.gap * scale();
        }
        position += glm::vec2(child_box.x, child_box.y) * scale();
        place(world, children, child, {glm::round(position), size}, inside, out);
    }
}

std::vector<UiElement> Ui::layout(const World& world) {
    Children children;
    std::vector<Entity> roots;
    for (const Entity entity : world.entities()) {
        const UiBox* box = world.get<UiBox>(entity);
        if (box == nullptr || !box->visible) continue;
        const Entity parent = world.parent(entity);
        if (world.get<UiBox>(parent) != nullptr) {
            children[parent.index].push_back(entity);
        } else {
            roots.push_back(entity);
        }
    }
    std::vector<UiElement> elements;
    scroll_limits_.clear();
    for (const Entity root : roots) {
        const UiBox& box = *world.get<UiBox>(root);
        const glm::vec2 size = measure(world, children, root, screen_);
        glm::vec2 position =
            anchor_point(box.anchor) * (screen_ - size) + glm::vec2(box.x, box.y) * scale();
        if (box.follow) {
            const std::optional<glm::vec2> target = project(world, world.parent(root));
            if (!target) continue;
            position =
                *target - anchor_point(box.anchor) * size + glm::vec2(box.x, box.y) * scale();
        }
        place(world, children, root, {glm::round(position), size}, {glm::vec2(0.0f), screen_},
              elements);
    }
    return elements;
}

void Ui::draw_text(const Text& text, const UiRect& area, glm::vec3 color, float opacity, int radius,
                   std::vector<UiQuad>& out) {
    const int size = text_size(text);
    const GlyphAtlas::Metrics metrics = atlas_.metrics(font(text), size);
    // The half pixel of slack keeps rounding from wrapping text that was measured to fit.
    const std::vector<Line> lines = break_lines(text, area.size.x + 0.5f);
    float baseline = area.position.y + metrics.ascent;
    for (const Line& line : lines) {
        const float room = area.size.x - line.width;
        float pen = area.position.x + room * 0.5f * static_cast<float>(text.align);
        char32_t previous = 0;
        for (const char32_t character : line.characters) {
            if (previous != 0) pen += atlas_.kerning(font(text), size, previous, character);
            const GlyphAtlas::Glyph glyph = atlas_.soft_glyph(font(text), size, character, radius);
            if (glyph.width > 0) {
                // Whole pixels keep the letters as sharp as they were drawn.
                out.push_back(
                    {glm::vec4(std::round(pen) + glyph.left, std::round(baseline) + glyph.top,
                               glyph.width, glyph.height),
                     glm::vec4(color, opacity), glm::vec2(glyph.x, glyph.y), 0.0f, UiQuad::kGlyph});
            }
            pen += glyph.advance;
            previous = character;
        }
        baseline += metrics.line_height;
    }
}

void Ui::draw_controls(const World& world, const UiElement& element, std::vector<UiQuad>& out) {
    const glm::vec2 position = element.rect.position;
    const glm::vec2 size = element.rect.size;
    const float opacity = control(world, element.entity) != nullptr ? 1.0f : 0.4f;
    if (const Slider* slider = world.get<Slider>(element.entity)) {
        // The middle of the knob goes from one end of the line to the other.
        const float knob = std::min(size.x, size.y);
        const float thick = std::max(std::round(knob * 0.3f), 1.0f);
        const float way = (size.x - knob) * share_of(*slider);
        const glm::vec2 line = position + glm::vec2(0.0f, std::round((size.y - thick) * 0.5f));
        out.push_back(make_box(line, {size.x, thick}, slider->track_color, opacity, thick * 0.5f));
        out.push_back(
            make_box(line, {way + knob * 0.5f, thick}, slider->fill_color, opacity, thick * 0.5f));
        out.push_back(make_box(position + glm::vec2(way, (size.y - knob) * 0.5f), glm::vec2(knob),
                               slider->knob_color, opacity, knob * 0.5f));
    }
    if (const Toggle* toggle = world.get<Toggle>(element.entity)) {
        const float radius = std::min(size.x, size.y) * 0.5f;
        const float gap = std::max(std::round(radius * 0.2f), 1.0f);
        const float knob = 2.0f * (radius - gap);
        out.push_back(make_box(position, size, toggle->on ? toggle->on_color : toggle->off_color,
                               opacity, radius));
        const float x = toggle->on ? size.x - knob - gap : gap;
        out.push_back(make_box(position + glm::vec2(x, (size.y - knob) * 0.5f), glm::vec2(knob),
                               toggle->knob_color, opacity, knob * 0.5f));
    }
    const auto limit = scroll_limits_.find(element.entity);
    if (limit != scroll_limits_.end() && limit->second > 0.0f) {
        const Scroll& scroll = *world.get<Scroll>(element.entity);
        const float padding = world.get<UiBox>(element.entity)->padding * scale();
        const float width = kBarWidth * scale();
        const float height = std::max(size.y - 2.0f * padding, 0.0f);
        const float length =
            std::max(height * height / (height + limit->second * scale()), 2.0f * width);
        const float share = std::min(scroll.offset / limit->second, 1.0f);
        out.push_back(make_box(
            position + glm::vec2(size.x - padding - width, padding + (height - length) * share),
            {width, length}, scroll.bar_color, 1.0f, width * 0.5f));
    }
}

void Ui::draw_text_input(const Text& text, const TextInput& input, const World& world,
                         Entity entity, const UiRect& area, std::vector<UiQuad>& out) {
    Text shown = text;
    shown.align = TextAlign::kLeft;
    const bool typing = entity == typing_;
    if (text.value.empty() && !typing) {
        shown.value = input.placeholder;
        shown.opacity *= 0.5f;
    }
    // Long text moves to the left, so that the caret can be seen.
    float move = 0.0f;
    if (typing) {
        Text start = shown;
        start.value.resize(editor_.caret(text.value));
        const float caret = break_lines(start, kNoLimit).front().width;
        const float width = std::max(std::round(text.size * scale() * 0.08f), 1.0f);
        move = std::max(caret + width - area.size.x, 0.0f);
        const bool blink = std::fmod(world.time(), 1.0) < 0.6;
        if (blink) {
            out.push_back(make_box(glm::round(area.position + glm::vec2(caret - move, 0.0f)),
                                   {width, area.size.y}, text.color, text.opacity, 0.0f));
        }
    }
    // Wide enough for one line of anything.
    draw_text(shown, {area.position - glm::vec2(move, 0.0f), {1e6f, area.size.y}}, shown.color,
              shown.opacity, 0, out);
}

std::vector<UiQuad> Ui::draw(const World& world, std::vector<std::string>& images, Errors& errors) {
    atlas_.begin_frame();
    std::vector<UiQuad> quads;
    for (const UiElement& element : layout(world)) {
        const auto& [entity, rect, clip] = element;
        const UiBox& box = *world.get<UiBox>(entity);
        const size_t first = quads.size();
        glm::vec3 color = box.color;
        if (const Button* button = world.get<Button>(entity);
            button != nullptr && button->enabled) {
            if (entity == pressed_ && entity == hovered_) {
                color = button->pressed_color;
            } else if (entity == hovered_ || entity == selected_) {
                color = button->hover_color;
            }
        }
        if (entity == selected_ || entity == typing_) {
            // An element without a button component has no other sign of being selected.
            if (world.get<Button>(entity) == nullptr) {
                const float ring = kRing * scale();
                const bool toggle = world.get<Toggle>(entity) != nullptr;
                const float radius = toggle ? rect.size.y * 0.5f : box.corner_radius * scale();
                quads.push_back(make_box(rect.position - ring, rect.size + 2.0f * ring,
                                         glm::vec3(1.0f), entity == typing_ ? 0.6f : 0.3f,
                                         radius + ring));
            }
        }
        if (box.opacity > 0.0f && rect.size.x > 0.0f && rect.size.y > 0.0f) {
            quads.push_back({glm::vec4(rect.position, rect.size), glm::vec4(color, box.opacity),
                             glm::vec2(0.0f), box.corner_radius * scale(), UiQuad::kBox});
        }
        if (const UiImage* image = world.get<UiImage>(entity);
            image != nullptr && image->opacity > 0.0f) {
            UiQuad quad{glm::vec4(rect.position, rect.size),
                        glm::vec4(image->color, image->opacity), glm::vec2(0.0f),
                        box.corner_radius * scale(), UiQuad::kImage};
            quad.turn = glm::radians(image->rotation);
            const auto found = std::find(images.begin(), images.end(), image->source);
            quad.image = static_cast<float>(found - images.begin());
            if (found == images.end()) images.push_back(image->source);
            quads.push_back(quad);
        }
        draw_controls(world, element, quads);
        const Text* text = world.get<Text>(entity);
        if (text != nullptr && text->opacity > 0.0f) {
            const float padding = box.padding * scale();
            const UiRect area{rect.position + padding, rect.size - 2.0f * padding};
            if (const TextInput* input = world.get<TextInput>(entity)) {
                // The box is drawn in full, and only the text is cut off.
                set_clip(quads, first, clip);
                const size_t letters = quads.size();
                draw_text_input(*text, *input, world, entity, area, quads);
                set_clip(quads, letters, overlap(clip, area));
                continue;
            }
            const Text filled = with_numbers(*text);
            if (text->shadow > 0.0f) {
                const float size = text->size * scale();
                const int radius = std::clamp(static_cast<int>(size * 0.07f), 1, 12);
                const float down = std::round(size * 0.04f);
                draw_text(filled, {area.position + glm::vec2(0.0f, down), area.size},
                          glm::vec3(0.0f), text->shadow * text->opacity, radius, quads);
            }
            draw_text(filled, area, text->color, text->opacity, 0, quads);
        }
        set_clip(quads, first, clip);
    }
    errors.insert(errors.end(), font_errors_.begin(), font_errors_.end());
    font_errors_.clear();
    return quads;
}

void Ui::click(World& world, Entity entity, std::vector<UiEvent>& events) {
    if (Toggle* toggle = world.get<Toggle>(entity)) {
        toggle->on = !toggle->on;
        events.push_back({UiEvent::Kind::kChange, entity});
    } else if (world.get<TextInput>(entity) != nullptr) {
        if (typing_ == entity) return;
        typing_ = entity;
        if (const Text* text = world.get<Text>(entity)) editor_.start(text->value);
    } else if (world.get<Slider>(entity) == nullptr) {
        events.push_back({UiEvent::Kind::kClick, entity});
    }
}

void Ui::reveal(World& world, const std::vector<UiElement>& elements, Entity entity) const {
    const auto rect_of = [&](Entity wanted) {
        for (const UiElement& element : elements) {
            if (element.entity == wanted) return element.rect;
        }
        return UiRect{};
    };
    UiRect rect = rect_of(entity);
    for (Entity parent = world.parent(entity); world.alive(parent); parent = world.parent(parent)) {
        const auto limit = scroll_limits_.find(parent);
        if (limit == scroll_limits_.end()) continue;
        const float padding = world.get<UiBox>(parent)->padding * scale();
        const UiRect view = rect_of(parent);
        const float above = view.position.y + padding - rect.position.y;
        const float below =
            rect.position.y + rect.size.y - (view.position.y + view.size.y - padding);
        float move = 0.0f;
        if (below > 0.0f) move = below;
        if (above > 0.0f) move = -above;
        Scroll& scroll = *world.get<Scroll>(parent);
        const float old = std::min(scroll.offset, limit->second);
        scroll.offset = std::clamp(old + move / scale(), 0.0f, limit->second);
        rect.position.y -= (scroll.offset - old) * scale();
    }
}

void Ui::navigate(World& world, const Input& input, const std::vector<UiElement>& elements,
                  std::vector<UiEvent>& events) {
    glm::ivec2 step(0);
    const auto act = [&](const std::string& key) {
        return static_cast<int>(repeat_.act(input, key));
    };
    bool clicked = input.pressed("enter");
    step.x += act("right") - act("left");
    step.y += act("down") - act("up");
    for (size_t i = 0; i < sticks_.size(); ++i) {
        const std::string pad = "pad" + std::to_string(i + 1) + "_";
        clicked = clicked || input.pressed(pad + "a");
        step.x += act(pad + "right") - act(pad + "left");
        step.y += act(pad + "down") - act(pad + "up");
        const glm::ivec2 stick(std::lround(input.value(pad + "left_x")),
                               -std::lround(input.value(pad + "left_y")));
        const bool moved = stick != sticks_[i];
        if (repeat_.act(pad + "stick", stick != glm::ivec2(0), moved)) step += stick;
        sticks_[i] = stick;
    }

    const UiElement* first = nullptr;
    const UiElement* current = nullptr;
    for (const UiElement& element : elements) {
        const Button* button = control(world, element.entity);
        if (button == nullptr) continue;
        if (element.entity == selected_) current = &element;
        if (first == nullptr || (button->selected && !control(world, first->entity)->selected)) {
            first = &element;
        }
    }
    if (current == nullptr) {
        // Nothing is selected until a player reaches for a key, unless the scene asks for it.
        const bool wanted =
            first != nullptr && (step != glm::ivec2(0) || control(world, first->entity)->selected);
        selected_ = wanted ? first->entity : Entity{};
        if (wanted) reveal(world, elements, selected_);
        if (wanted && clicked) click(world, selected_, events);
        return;
    }
    if (Slider* slider = world.get<Slider>(selected_); slider != nullptr && step.x != 0) {
        const float size = slider->step > 0.0f ? slider->step : (slider->max - slider->min) / 20.0f;
        if (set_value(*slider, slider->value + size * static_cast<float>(step.x))) {
            events.push_back({UiEvent::Kind::kChange, selected_});
        }
        step.x = 0;
    }
    if (step != glm::ivec2(0)) {
        // The closest element that way. Being off to the side counts twice.
        const glm::vec2 direction = glm::normalize(glm::vec2(step));
        float best = kNoLimit;
        const glm::vec2 from = current->rect.position + current->rect.size * 0.5f;
        for (const UiElement& element : elements) {
            if (control(world, element.entity) == nullptr || element.entity == current->entity) {
                continue;
            }
            const glm::vec2 way = element.rect.position + element.rect.size * 0.5f - from;
            const float ahead = glm::dot(way, direction);
            const float cost = ahead + 2.0f * glm::length(way - ahead * direction);
            if (ahead <= 0.5f || cost >= best) continue;
            best = cost;
            selected_ = element.entity;
        }
        reveal(world, elements, selected_);
    }
    if (clicked) click(world, selected_, events);
}

void Ui::use_mouse(World& world, const Input& input, const std::vector<UiElement>& elements,
                   std::vector<UiEvent>& events) {
    // The frontmost element under the mouse hides what is behind it, unless it is see-through.
    const glm::vec2 mouse = input.mouse();
    hovered_ = {};
    float wheel = input.value("wheel");
    bool covered = false;
    for (auto element = elements.rbegin(); element != elements.rend() && !covered; ++element) {
        if (!element->rect.contains(mouse) || !element->clip.contains(mouse)) continue;
        const Entity entity = element->entity;
        const bool usable =
            world.get<Button>(entity) != nullptr || control(world, entity) != nullptr;
        if (usable && hovered_ == Entity{}) hovered_ = entity;
        covered = usable || world.get<UiBox>(entity)->opacity > 0.0f;
    }
    // A list moves too when the mouse is over something in it.
    for (auto element = elements.rbegin(); element != elements.rend() && wheel != 0.0f; ++element) {
        const auto limit = scroll_limits_.find(element->entity);
        if (limit == scroll_limits_.end() || limit->second <= 0.0f) continue;
        if (!element->rect.contains(mouse) || !element->clip.contains(mouse)) continue;
        float& offset = world.get<Scroll>(element->entity)->offset;
        offset = std::clamp(offset - std::exchange(wheel, 0.0f) * kWheelStep, 0.0f, limit->second);
    }

    if (mouse != last_mouse_) selected_ = hovered_;
    last_mouse_ = mouse;
    if (input.pressed("mouse_left")) {
        pressed_ = hovered_;
        if (typing_ != hovered_) typing_ = {};
    }
    // A slider follows the mouse until the button is let go, also outside of its rectangle.
    if (Slider* slider = world.get<Slider>(pressed_);
        slider != nullptr && control(world, pressed_) != nullptr) {
        selected_ = pressed_;
        for (const UiElement& element : elements) {
            if (element.entity != pressed_) continue;
            const float knob = std::min(element.rect.size.x, element.rect.size.y);
            const float share = (mouse.x - element.rect.position.x - knob * 0.5f) /
                                std::max(element.rect.size.x - knob, 1.0f);
            const float value =
                slider->min + std::clamp(share, 0.0f, 1.0f) * (slider->max - slider->min);
            if (set_value(*slider, value)) events.push_back({UiEvent::Kind::kChange, pressed_});
        }
    }
    if (input.released("mouse_left")) {
        if (pressed_ == hovered_ && control(world, pressed_) != nullptr) {
            click(world, pressed_, events);
        }
        pressed_ = {};
    }
}

std::vector<UiEvent> Ui::update(World& world, const Input& input, Errors& errors) {
    std::vector<UiEvent> events;
    if (world.with<Button>().empty() && world.with<Slider>().empty() &&
        world.with<Toggle>().empty() && world.with<TextInput>().empty() &&
        world.with<Scroll>().empty() && input.clicks().empty()) {
        typing_ = {};
        return events;
    }
    const std::vector<UiElement> elements = layout(world);
    const Entity before = selected_;

    const bool visible = std::any_of(elements.begin(), elements.end(),
                                     [&](const UiElement& e) { return e.entity == typing_; });
    if (!visible || control(world, typing_) == nullptr) typing_ = {};
    use_mouse(world, input, elements, events);
    for (const std::string& name : input.clicks()) {
        std::vector<std::string> names;
        bool found = false;
        for (const UiElement& element : elements) {
            if (control(world, element.entity) == nullptr) continue;
            names.push_back(world.name(element.entity));
            if (names.back() != name) continue;
            reveal(world, elements, element.entity);
            selected_ = element.entity;
            click(world, element.entity, events);
            found = true;
        }
        if (!found) {
            errors.push_back({"there is no visible, enabled button named \"" + name + "\"",
                              suggest(name, names)});
        }
    }
    Text* text = world.get<Text>(typing_);
    const TextInput* line = world.get<TextInput>(typing_);
    if (text != nullptr && line != nullptr) {
        if (editor_.update(text->value, input, repeat_, static_cast<size_t>(line->max_length))) {
            events.push_back({UiEvent::Kind::kChange, typing_});
        }
        const bool enter = input.pressed("enter") || input.pressed("numpad_enter");
        if (enter) events.push_back({UiEvent::Kind::kSubmit, typing_});
        if (enter || input.pressed("escape")) typing_ = {};
    } else {
        navigate(world, input, elements, events);
    }
    if (selected_ != before && world.alive(selected_)) {
        events.insert(events.begin(), {UiEvent::Kind::kSelect, selected_});
    }
    return events;
}

Json Ui::describe(const World& world) {
    Json list = Json::object();
    for (const auto& [entity, rect, clip] : layout(world)) {
        Json entry = Json::object();
        if (const Text* text = world.get<Text>(entity)) entry["text"] = text->value;
        if (const Slider* slider = world.get<Slider>(entity)) {
            entry["slider"] = number_to_json(slider->value);
        }
        if (const Toggle* toggle = world.get<Toggle>(entity)) entry["toggle"] = toggle->on;
        if (world.get<TextInput>(entity) != nullptr) {
            entry["text_input"] = entity == typing_ ? "typing" : "waiting";
        }
        if (const auto limit = scroll_limits_.find(entity); limit != scroll_limits_.end()) {
            const float offset = std::min(world.get<Scroll>(entity)->offset, limit->second);
            entry["scroll"] = {{"offset", number_to_json(offset)},
                               {"max", number_to_json(limit->second)}};
        }
        if (const bool usable = control(world, entity) != nullptr;
            usable || world.get<Button>(entity) != nullptr) {
            entry["button"] = !usable ? "disabled" : entity == selected_ ? "selected" : "enabled";
        }
        const UiRect shown = overlap(rect, clip);
        if (rect.size.x > 0.0f && rect.size.y > 0.0f &&
            (shown.size.x <= 0.0f || shown.size.y <= 0.0f)) {
            entry["out_of_sight"] = true;
        }
        Json bounds = Json::array();
        for (const float value : {rect.position.x, rect.position.y, rect.size.x, rect.size.y}) {
            bounds.push_back(static_cast<int64_t>(std::lround(value / scale())));
        }
        entry["bounds"] = std::move(bounds);
        list[world.name(entity)] = std::move(entry);
    }
    return list;
}

}  // namespace kiln
