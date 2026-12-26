#pragma once

#include <cstddef>
#include <map>
#include <string>

#include "kiln/sim/input.h"

namespace kiln {

// Lets a key that is held count again and again after a moment, as in other programs.
class Repeat {
public:
    // Must be called once in every tick. Returns whether to act in this one.
    bool act(const std::string& key, bool down, bool pressed);
    bool act(const Input& input, const std::string& key) {
        return act(key, input.down(key), input.pressed(key));
    }

private:
    std::map<std::string, int> held_;  // for how many ticks
};

// Changes one line of UTF-8 text with the keyboard.
class LineEditor {
public:
    void start(const std::string& text) { caret_ = text.size(); }
    // Returns whether the text has changed. At most this many characters fit.
    bool update(std::string& text, const Input& input, Repeat& repeat, size_t max_length);
    // In bytes from the start of the text.
    size_t caret(const std::string& text) const;

private:
    size_t caret_ = 0;
};

}  // namespace kiln
