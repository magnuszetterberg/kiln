#include "kiln/sim/input.h"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "kiln/core/text.h"

namespace kiln {

void Input::press(const std::string& key) {
    if (down_.insert(key).second) pressed_.insert(key);
}

void Input::release(const std::string& key) {
    if (down_.erase(key) > 0) released_.insert(key);
}

void Input::release_all() {
    while (!down_.empty()) release(std::string(*down_.begin()));
    axes_.clear();
}

void Input::set_connected(int gamepad, bool connected) {
    connected_[static_cast<size_t>(gamepad)] = connected;
}

void Input::begin_tick() {
    for (const auto& [action, inputs] : actions_) {
        if (std::abs(value(action)) > 0.5f) {
            press(action);
        } else {
            release(action);
        }
    }
}

void Input::end_tick() {
    pressed_.clear();
    released_.clear();
    clicks_.clear();
    typed_.clear();
    axes_.erase("wheel");
}

float Input::value(const std::string& name) const {
    if (const auto action = actions_.find(name); action != actions_.end()) {
        float sum = 0.0f;
        for (const std::string& input : action->second) {
            const bool negative = input.starts_with('-');
            sum += negative ? -value(input.substr(1)) : value(input);
        }
        return std::clamp(sum, -1.0f, 1.0f);
    }
    if (const auto axis = axes_.find(name); axis != axes_.end()) return axis->second;
    // A key that was tapped between two ticks still counts for one.
    return down(name) || pressed(name) ? 1.0f : 0.0f;
}

bool Input::is_name(const std::string& name) const {
    return is_key(name) || is_axis(name) || actions_.contains(name);
}

std::vector<std::string> Input::names() const {
    std::vector<std::string> names;
    for (const auto& [action, inputs] : actions_) names.push_back(action);
    names.insert(names.end(), key_names().begin(), key_names().end());
    names.insert(names.end(), axis_names().begin(), axis_names().end());
    return names;
}

InputScript InputScript::parse(const std::string& text, const std::string& file, Errors& errors) {
    const std::vector<std::string> actions = {"press", "release", "tap",  "axis",
                                              "mouse", "type",    "click"};
    InputScript script;
    std::istringstream lines(text);
    std::string line;
    for (int number = 1; std::getline(lines, line); ++number) {
        std::istringstream words(line);
        std::string first;
        if (!(words >> first) || first.starts_with('#')) continue;
        const auto fail = [&](const std::string& message, const std::string& hint) {
            errors.push_back({message, hint, file, number});
        };
        std::istringstream tick_text(first);
        uint64_t tick = 0;
        Event event;
        if (first.starts_with('-') || !(tick_text >> tick) || !tick_text.eof() ||
            !(words >> event.action)) {
            fail("an input line must start with a tick and an action", "for example: 30 tap space");
            continue;
        }
        if (std::find(actions.begin(), actions.end(), event.action) == actions.end()) {
            fail("there is no input action \"" + event.action + "\"",
                 suggest(event.action, actions));
            continue;
        }
        if (event.action == "mouse") {
            std::string extra;
            if (!(words >> event.position.x >> event.position.y) || words >> extra) {
                fail("mouse needs an x and a y position", "for example: 30 mouse 640 360");
                continue;
            }
        } else if (event.action == "axis") {
            std::string extra;
            if (!(words >> event.name >> event.position.x) || words >> extra ||
                std::abs(event.position.x) > 1.0f) {
                fail("axis needs a name and a value from -1 to 1",
                     "for example: 30 axis pad1_left_x 0.5");
                continue;
            }
            if (!is_axis(event.name)) {
                fail("there is no axis \"" + event.name + "\"", suggest(event.name, axis_names()));
                continue;
            }
        } else {
            std::getline(words >> std::ws, event.name);
            const size_t end = event.name.find_last_not_of(" \t\r");
            event.name.resize(end == std::string::npos ? 0 : end + 1);
            const bool key = event.action != "click" && event.action != "type";
            if (key && !is_key(event.name)) {
                fail("there is no key \"" + event.name + "\"", suggest(event.name, key_names()));
                continue;
            }
            if (event.name.empty()) {
                if (event.action == "type") {
                    fail("type needs text", "for example: 30 type hello");
                } else {
                    fail("click needs the name of a button's entity",
                         "for example: 30 click play_button");
                }
                continue;
            }
        }
        script.events_[tick].push_back(event);
        if (event.action == "tap") script.events_[tick + 1].push_back({"release", event.name});
    }
    return script;
}

void InputScript::apply(uint64_t tick, Input& input) const {
    const auto found = events_.find(tick);
    if (found == events_.end()) return;
    for (const Event& event : found->second) {
        if (event.action == "press" || event.action == "tap") input.press(event.name);
        if (event.action == "release") input.release(event.name);
        if (event.action == "axis") input.set_axis(event.name, event.position.x);
        if (event.action == "mouse") input.move_mouse(event.position);
        if (event.action == "type") input.type(event.name);
        if (event.action == "click") input.click(event.name);
    }
}

}  // namespace kiln
