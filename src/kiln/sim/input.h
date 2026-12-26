#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "kiln/core/input_names.h"
#include "kiln/core/result.h"
#include "kiln/scene/project.h"

namespace kiln {

// What the player does: keys and buttons that are held, what changed during the current tick,
// sticks and triggers, and the mouse. Actions from the project settings work like keys and axes.
class Input {
public:
    explicit Input(NamesByName actions = {}) : actions_(std::move(actions)) {}

    void press(const std::string& key);
    void release(const std::string& key);
    // From -1 to 1. Right and up are positive.
    void set_axis(const std::string& axis, float value) { axes_[axis] = value; }
    void set_connected(int gamepad, bool connected);
    // Finds out which actions changed. Must be called when a tick begins.
    void begin_tick();
    // Lets go of all keys, sticks, and triggers.
    void release_all();
    // Forgets the changes of the last tick. Held keys stay held.
    void end_tick();

    // In screen pixels from the top left corner.
    void move_mouse(glm::vec2 position) { mouse_ = position; }
    // Where the screen begins in the window, if there are bars around it.
    void set_screen_corner(glm::vec2 corner) { corner_ = corner; }
    glm::vec2 screen_corner() const { return corner_; }
    glm::vec2 mouse() const { return mouse_; }
    // Size of the screen that the mouse is on.
    void set_screen(glm::vec2 size) { screen_ = size; }
    glm::vec2 screen() const { return screen_; }

    // Turns the mouse wheel during this tick. Away from the player is positive.
    void scroll(float steps) { axes_["wheel"] += steps; }
    // Characters from the keyboard, as UTF-8.
    void type(const std::string& text) { typed_ += text; }
    const std::string& typed() const { return typed_; }
    // Whether keys go to a text_input right now.
    void set_typing(bool typing) { typing_ = typing; }
    bool typing() const { return typing_; }

    // Clicks a UI button by name, wherever it is.
    void click(const std::string& button) { clicks_.push_back(button); }
    const std::vector<std::string>& clicks() const { return clicks_; }

    // These accept keys and actions. An action is down when it is more than half way.
    bool down(const std::string& name) const { return down_.contains(name); }
    bool pressed(const std::string& name) const { return pressed_.contains(name); }
    bool released(const std::string& name) const { return released_.contains(name); }
    // Accepts axes, actions, and keys, which are 0 or 1.
    float value(const std::string& name) const;
    bool connected(int gamepad) const { return connected_[static_cast<size_t>(gamepad)]; }

    bool is_name(const std::string& name) const;
    std::vector<std::string> names() const;

private:
    NamesByName actions_;
    std::set<std::string> down_;
    std::set<std::string> pressed_;
    std::set<std::string> released_;
    std::map<std::string, float> axes_;
    std::array<bool, kMaxGamepads> connected_{};
    std::vector<std::string> clicks_;
    glm::vec2 mouse_{-1.0f};
    glm::vec2 screen_{1.0f};
    glm::vec2 corner_{0.0f};
    std::string typed_;
    bool typing_ = false;
};

// Input planned ahead of time. Each line of the file is "<tick> <action>", where the action is
// press, release, or tap with a key, axis with a name and value, mouse with x and y, type with
// text, or click with a button's entity name. Lines starting with # are ignored.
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
