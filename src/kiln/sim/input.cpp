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
}

InputScript InputScript::parse(const std::string& text, const std::string& file, Errors& errors) {
    InputScript script;
    std::istringstream lines(text);
    std::string line;
    for (int number = 1; std::getline(lines, line); ++number) {
        std::istringstream words(line);
        std::string first;
        if (!(words >> first) || first.starts_with('#')) continue;
        std::istringstream tick_text(first);
        uint64_t tick = 0;
        std::string action;
        std::string key;
        std::string extra;
        if (first.starts_with('-') || !(tick_text >> tick) || !tick_text.eof() ||
            !(words >> action >> key) || words >> extra) {
            errors.push_back({"cannot read this input line",
                              "write it as \"<tick> press|release|tap <key>\"", file, number});
            continue;
        }
        const std::vector<std::string> actions = {"press", "release", "tap"};
        if (std::find(actions.begin(), actions.end(), action) == actions.end()) {
            errors.push_back({"there is no input action \"" + action + "\"",
                              suggest(action, actions), file, number});
            continue;
        }
        if (std::find(key_names().begin(), key_names().end(), key) == key_names().end()) {
            errors.push_back(
                {"there is no key \"" + key + "\"", suggest(key, key_names()), file, number});
            continue;
        }
        script.events_[tick].push_back({action != "release", key});
        if (action == "tap") script.events_[tick + 1].push_back({false, key});
    }
    return script;
}

void InputScript::apply(uint64_t tick, Input& input) const {
    const auto found = events_.find(tick);
    if (found == events_.end()) return;
    for (const Event& event : found->second) {
        if (event.press) {
            input.press(event.key);
        } else {
            input.release(event.key);
        }
    }
}

}  // namespace kiln
