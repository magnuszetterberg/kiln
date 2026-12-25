#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

// Names of all keys and mouse buttons, as used by scripts and input files.
const std::vector<std::string>& key_names();

// Which keys are held, what changed during the current tick, and where the mouse is.
class Input {
public:
    void press(const std::string& key);
    void release(const std::string& key);
    // Forgets the changes of the last tick. Held keys stay held.
    void end_tick();

    // In screen pixels from the top left corner.
    void move_mouse(glm::vec2 position) { mouse_ = position; }
    glm::vec2 mouse() const { return mouse_; }

    // Clicks a UI button by name, wherever it is.
    void click(const std::string& button) { clicks_.push_back(button); }
    const std::vector<std::string>& clicks() const { return clicks_; }

    bool down(const std::string& key) const { return down_.contains(key); }
    bool pressed(const std::string& key) const { return pressed_.contains(key); }
    bool released(const std::string& key) const { return released_.contains(key); }

private:
    std::set<std::string> down_;
    std::set<std::string> pressed_;
    std::set<std::string> released_;
    std::vector<std::string> clicks_;
    glm::vec2 mouse_{-1.0f};
};

// Key presses planned ahead of time. Each line of the file is "<tick> <action>", where the
// action is press, release, or tap with a key, mouse with x and y, or click with a button's entity
// name. Lines starting with # are ignored.
class InputScript {
public:
    static InputScript parse(const std::string& text, const std::string& file, Errors& errors);
    void apply(uint64_t tick, Input& input) const;

private:
    struct Event {
        std::string action;
        std::string name;
        glm::vec2 position{0.0f};
    };
    std::map<uint64_t, std::vector<Event>> events_;
};

}  // namespace kiln
