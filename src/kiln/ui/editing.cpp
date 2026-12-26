#include "kiln/ui/editing.h"

#include <algorithm>

#include "kiln/ui/glyph_atlas.h"

namespace kiln {
namespace {

// Bytes that continue a character.
bool inside(const std::string& text, size_t position) {
    return position < text.size() && (static_cast<unsigned char>(text[position]) & 0xC0) == 0x80;
}

size_t before(const std::string& text, size_t position) {
    if (position > 0) --position;
    while (position > 0 && inside(text, position)) --position;
    return position;
}

size_t after(const std::string& text, size_t position) {
    if (position < text.size()) ++position;
    while (inside(text, position)) ++position;
    return position;
}

size_t count_characters(const std::string& text) {
    size_t count = 0;
    for (size_t offset = 0; offset < text.size(); ++count) next_character(text, offset);
    return count;
}

}  // namespace

bool Repeat::act(const std::string& key, bool down, bool pressed) {
    constexpr int kDelay = 24;  // ticks, which is 0.4 seconds at the usual rate
    constexpr int kEvery = 3;
    if (pressed) {
        held_[key] = 0;
        return true;
    }
    const auto held = held_.find(key);
    if (held == held_.end()) return false;
    if (!down) {
        held_.erase(held);
        return false;
    }
    ++held->second;
    return held->second >= kDelay && (held->second - kDelay) % kEvery == 0;
}

size_t LineEditor::caret(const std::string& text) const {
    // A script may have changed the text.
    size_t position = std::min(caret_, text.size());
    while (position > 0 && inside(text, position)) --position;
    return position;
}

bool LineEditor::update(std::string& text, const Input& input, Repeat& repeat, size_t max_length) {
    const std::string old = text;
    caret_ = caret(text);
    size_t room = max_length - std::min(count_characters(text), max_length);
    for (size_t offset = 0; offset < input.typed().size() && room > 0; --room) {
        const size_t start = offset;
        next_character(input.typed(), offset);
        text.insert(caret_, input.typed(), start, offset - start);
        caret_ += offset - start;
    }
    if (repeat.act(input, "backspace")) {
        const size_t start = before(text, caret_);
        text.erase(start, caret_ - start);
        caret_ = start;
    }
    if (repeat.act(input, "delete")) text.erase(caret_, after(text, caret_) - caret_);
    if (repeat.act(input, "left")) caret_ = before(text, caret_);
    if (repeat.act(input, "right")) caret_ = after(text, caret_);
    if (input.pressed("home")) caret_ = 0;
    if (input.pressed("end")) caret_ = text.size();
    return text != old;
}

}  // namespace kiln
