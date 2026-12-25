#include "kiln/sim/input.h"

#include <algorithm>
#include <sstream>

#include "kiln/core/text.h"

namespace kiln {

const std::vector<std::string>& key_names() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> list = {
            "left",      "right", "up",   "down", "space",      "enter",       "escape",      "tab",
            "backspace", "shift", "ctrl", "alt",  "mouse_left", "mouse_right", "mouse_middle"};
        for (char c = 'a'; c <= 'z'; ++c) list.emplace_back(1, c);
        for (char c = '0'; c <= '9'; ++c) list.emplace_back(1, c);
        return list;
    }();
    return names;
}

void Input::press(const std::string& key) {
    if (down_.insert(key).second) pressed_.insert(key);
}

void Input::release(const std::string& key) {
    if (down_.erase(key) > 0) released_.insert(key);
}

void Input::end_tick() {
    pressed_.clear();
    released_.clear();
    clicks_.clear();
}

InputScript InputScript::parse(const std::string& text, const std::string& file, Errors& errors) {
    const std::vector<std::string> actions = {"press", "release", "tap", "mouse", "click"};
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
        } else {
            std::getline(words >> std::ws, event.name);
            const size_t end = event.name.find_last_not_of(" \t\r");
            event.name.resize(end == std::string::npos ? 0 : end + 1);
            const bool key = event.action != "click";
            if (key && std::find(key_names().begin(), key_names().end(), event.name) ==
                           key_names().end()) {
                fail("there is no key \"" + event.name + "\"", suggest(event.name, key_names()));
                continue;
            }
            if (event.name.empty()) {
                fail("click needs the name of a button's entity",
                     "for example: 30 click play_button");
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
        if (event.action == "mouse") input.move_mouse(event.position);
        if (event.action == "click") input.click(event.name);
    }
}

}  // namespace kiln
