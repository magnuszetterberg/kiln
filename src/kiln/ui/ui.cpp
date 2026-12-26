#include "kiln/ui/ui.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

#include "kiln/core/text.h"

namespace kiln {
namespace {

// Where an anchor sits in its parent: 0 is left or top, 1 is right or bottom.
glm::vec2 anchor_point(UiAnchor anchor) {
    const int index = static_cast<int>(anchor);
    return {static_cast<float>(index % 3) * 0.5f, static_cast<float>(index / 3) * 0.5f};
}

}  // namespace

Ui::Ui(int design_width, int design_height, std::filesystem::path root)
    : design_(static_cast<float>(design_width), static_cast<float>(design_height)),
      screen_(design_),
      root_(std::move(root)) {}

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
    const std::vector<Entity> cameras = world.with<Camera>();
    if (cameras.empty() || !world.alive(parent)) return std::nullopt;
    const glm::vec3 point = glm::inverse(world.world_matrix(cameras.front())) *
                            glm::vec4(glm::vec3(world.world_matrix(parent)[3]), 1.0f);
    if (point.z > -world.get<Camera>(cameras.front())->near_plane) return std::nullopt;
    const float half_height =
        -point.z * std::tan(glm::radians(world.get<Camera>(cameras.front())->fov) * 0.5f);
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

glm::vec2 Ui::measure(const World& world, const Children& children, Entity entity,
                      glm::vec2 available) {
    const UiBox& box = *world.get<UiBox>(entity);
    glm::vec2 size = glm::vec2(box.width, box.height) * scale();
    if (box.fill_x) size.x = available.x;
    if (box.fill_y) size.y = available.y;
    if (size.x > 0.0f && size.y > 0.0f) return size;

    const float padding = box.padding * scale();
    const float gap = box.gap * scale();
    glm::vec2 content(0.0f);
    if (const Text* text = world.get<Text>(entity)) {
        const float max_width =
            size.x > 0.0f ? size.x - 2.0f * padding : std::numeric_limits<float>::max();
        const std::vector<Line> lines = break_lines(*text, max_width);
        for (const Line& line : lines) content.x = std::max(content.x, std::ceil(line.width));
        content.y = std::ceil(atlas_.metrics(font(*text), text_size(*text)).line_height *
                              static_cast<float>(lines.size()));
    }
    const auto found = children.find(entity.index);
    if (found != children.end()) {
        glm::vec2 stacked(0.0f);
        const int along = box.stack == UiStack::kRow ? 0 : 1;
        for (const Entity child : found->second) {
            const UiBox& child_box = *world.get<UiBox>(child);
            // A child that fills its parent cannot decide the parent's size.
            const glm::vec2 inner = glm::max(size - 2.0f * padding, glm::vec2(0.0f));
            const glm::vec2 child_size = measure(world, children, child, inner);
            const glm::vec2 offset = glm::vec2(child_box.x, child_box.y) * scale();
            if (box.stack == UiStack::kNone) {
                stacked = glm::max(stacked, child_size + glm::abs(offset));
            } else {
                stacked[along] += child_size[along] + (child == found->second.front() ? 0.0f : gap);
                stacked[1 - along] = std::max(stacked[1 - along], child_size[1 - along]);
            }
        }
        content = glm::max(content, stacked);
    }
    if (size.x <= 0.0f) size.x = content.x + 2.0f * padding;
    if (size.y <= 0.0f) size.y = content.y + 2.0f * padding;
    return size;
}

void Ui::place(const World& world, const Children& children, Entity entity, const UiRect& rect,
               std::vector<UiElement>& out) {
    out.push_back({entity, rect});
    const auto found = children.find(entity.index);
    if (found == children.end()) return;
    const UiBox& box = *world.get<UiBox>(entity);
    const float padding = box.padding * scale();
    const glm::vec2 origin = rect.position + padding;
    const glm::vec2 inner = glm::max(rect.size - 2.0f * padding, glm::vec2(0.0f));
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
        place(world, children, child, {glm::round(position), size}, out);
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
        place(world, children, root, {glm::round(position), size}, elements);
    }
    return elements;
}

void Ui::draw_text(const Text& text, const UiRect& area, glm::vec3 color, float opacity,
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
            const GlyphAtlas::Glyph glyph = atlas_.glyph(font(text), size, character);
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

std::vector<UiQuad> Ui::draw(const World& world, std::vector<std::string>& images, Errors& errors) {
    atlas_.begin_frame();
    std::vector<UiQuad> quads;
    for (const auto& [entity, rect] : layout(world)) {
        const UiBox& box = *world.get<UiBox>(entity);
        glm::vec3 color = box.color;
        if (const Button* button = world.get<Button>(entity);
            button != nullptr && button->enabled) {
            if (entity == pressed_ && entity == hovered_) {
                color = button->pressed_color;
            } else if (entity == hovered_ || entity == selected_) {
                color = button->hover_color;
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
        if (const Text* text = world.get<Text>(entity)) {
            const float padding = box.padding * scale();
            const UiRect area{rect.position + padding, rect.size - 2.0f * padding};
            if (text->opacity <= 0.0f) continue;
            if (text->shadow > 0.0f) {
                const float offset = std::max(std::round(text->size * scale() * 0.06f), 1.0f);
                draw_text(*text, {area.position + offset, area.size}, glm::vec3(0.0f),
                          text->shadow * text->opacity, quads);
            }
            draw_text(*text, area, text->color, text->opacity, quads);
        }
    }
    errors.insert(errors.end(), font_errors_.begin(), font_errors_.end());
    font_errors_.clear();
    return quads;
}

bool Ui::navigate(const World& world, const Input& input, const std::vector<UiElement>& elements) {
    glm::ivec2 step(0);
    bool click = input.pressed("enter");
    step.x += static_cast<int>(input.pressed("right")) - static_cast<int>(input.pressed("left"));
    step.y += static_cast<int>(input.pressed("down")) - static_cast<int>(input.pressed("up"));
    for (size_t i = 0; i < sticks_.size(); ++i) {
        const std::string pad = "pad" + std::to_string(i + 1) + "_";
        const auto pressed = [&](const char* name) {
            return static_cast<int>(input.pressed(pad + name));
        };
        click = click || pressed("a") != 0;
        step.x += pressed("right") - pressed("left");
        step.y += pressed("down") - pressed("up");
        const glm::ivec2 stick(std::lround(input.value(pad + "left_x")),
                               -std::lround(input.value(pad + "left_y")));
        if (stick != sticks_[i]) step += stick;
        sticks_[i] = stick;
    }

    const UiElement* first = nullptr;
    const UiElement* current = nullptr;
    for (const UiElement& element : elements) {
        const Button* button = world.get<Button>(element.entity);
        if (button == nullptr || !button->enabled) continue;
        if (element.entity == selected_) current = &element;
        if (first == nullptr || (button->selected && !world.get<Button>(first->entity)->selected)) {
            first = &element;
        }
    }
    if (current == nullptr) {
        // Nothing is selected until a player reaches for a key, unless the scene asks for it.
        const bool wanted = first != nullptr &&
                            (step != glm::ivec2(0) || world.get<Button>(first->entity)->selected);
        selected_ = wanted ? first->entity : Entity{};
        return wanted && click;
    }
    if (step == glm::ivec2(0)) return click;

    // The closest button that way. Being off to the side counts twice.
    const glm::vec2 direction = glm::normalize(glm::vec2(step));
    float best = std::numeric_limits<float>::max();
    const glm::vec2 from = current->rect.position + current->rect.size * 0.5f;
    for (const UiElement& element : elements) {
        const Button* button = world.get<Button>(element.entity);
        if (button == nullptr || !button->enabled || element.entity == current->entity) continue;
        const glm::vec2 way = element.rect.position + element.rect.size * 0.5f - from;
        const float ahead = glm::dot(way, direction);
        const float cost = ahead + 2.0f * glm::length(way - ahead * direction);
        if (ahead <= 0.5f || cost >= best) continue;
        best = cost;
        selected_ = element.entity;
    }
    return click;
}

std::vector<Entity> Ui::update(const World& world, const Input& input, Errors& errors) {
    std::vector<Entity> clicked;
    if (world.with<Button>().empty() && input.clicks().empty()) return clicked;
    const std::vector<UiElement> elements = layout(world);

    // The frontmost element under the mouse hides what is behind it, unless it is see-through.
    hovered_ = {};
    for (auto element = elements.rbegin(); element != elements.rend(); ++element) {
        if (!element->rect.contains(input.mouse())) continue;
        const bool button = world.get<Button>(element->entity) != nullptr;
        if (button) hovered_ = element->entity;
        if (button || world.get<UiBox>(element->entity)->opacity > 0.0f) break;
    }
    if (input.mouse() != last_mouse_) selected_ = hovered_;
    last_mouse_ = input.mouse();
    if (navigate(world, input, elements)) clicked.push_back(selected_);
    if (input.pressed("mouse_left")) pressed_ = hovered_;
    if (input.released("mouse_left")) {
        const Button* button = world.get<Button>(pressed_);
        if (pressed_ == hovered_ && button != nullptr && button->enabled)
            clicked.push_back(pressed_);
        pressed_ = {};
    }

    for (const std::string& name : input.clicks()) {
        std::vector<std::string> names;
        bool found = false;
        for (const UiElement& element : elements) {
            const Button* button = world.get<Button>(element.entity);
            if (button == nullptr || !button->enabled) continue;
            names.push_back(world.name(element.entity));
            if (names.back() != name) continue;
            clicked.push_back(element.entity);
            found = true;
        }
        if (!found) {
            errors.push_back({"there is no visible, enabled button named \"" + name + "\"",
                              suggest(name, names)});
        }
    }
    return clicked;
}

Json Ui::describe(const World& world) {
    Json list = Json::object();
    for (const auto& [entity, rect] : layout(world)) {
        Json entry = Json::object();
        if (const Text* text = world.get<Text>(entity)) entry["text"] = text->value;
        if (const Button* button = world.get<Button>(entity)) {
            entry["button"] = !button->enabled      ? "disabled"
                              : entity == selected_ ? "selected"
                                                    : "enabled";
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
