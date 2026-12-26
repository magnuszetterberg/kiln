#include "kiln/core/input_names.h"

#include <set>

namespace kiln {
namespace {

std::set<std::string> as_set(const std::vector<std::string>& names) {
    return {names.begin(), names.end()};
}

}  // namespace

const std::vector<std::string>& gamepad_buttons() {
    static const std::vector<std::string> names = {
        "a",     "b",     "x",     "y",          "left_shoulder", "right_shoulder",
        "back",  "start", "guide", "left_stick", "right_stick",   "up",
        "right", "down",  "left"};
    return names;
}

const std::vector<std::string>& gamepad_axes() {
    static const std::vector<std::string> names = {"left_x",  "left_y",       "right_x",
                                                   "right_y", "left_trigger", "right_trigger"};
    return names;
}

std::string gamepad_name(int number, const std::string& part) {
    return "pad" + std::to_string(number + 1) + "_" + part;
}

const std::vector<std::string>& key_names() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> list = {
            "left",          "right",        "up",          "down",
            "space",         "enter",        "escape",      "tab",
            "backspace",     "shift",        "ctrl",        "alt",
            "insert",        "delete",       "home",        "end",
            "page_up",       "page_down",    "comma",       "period",
            "slash",         "semicolon",    "apostrophe",  "left_bracket",
            "right_bracket", "minus",        "equal",       "backquote",
            "backslash",     "numpad_enter", "numpad_add",  "numpad_subtract",
            "mouse_left",    "mouse_right",  "mouse_middle"};
        for (char c = 'a'; c <= 'z'; ++c) list.emplace_back(1, c);
        for (char c = '0'; c <= '9'; ++c) list.emplace_back(1, c);
        for (char c = '0'; c <= '9'; ++c) list.push_back(std::string("numpad_") + c);
        for (int i = 1; i <= 12; ++i) list.push_back("f" + std::to_string(i));
        for (int pad = 0; pad < kMaxGamepads; ++pad) {
            for (const std::string& button : gamepad_buttons()) {
                list.push_back(gamepad_name(pad, button));
            }
        }
        return list;
    }();
    return names;
}

const std::vector<std::string>& axis_names() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> list;
        for (int pad = 0; pad < kMaxGamepads; ++pad) {
            for (const std::string& axis : gamepad_axes()) list.push_back(gamepad_name(pad, axis));
        }
        list.emplace_back("wheel");  // of the mouse, for one tick
        return list;
    }();
    return names;
}

bool is_key(const std::string& name) {
    static const std::set<std::string> names = as_set(key_names());
    return names.contains(name);
}

bool is_axis(const std::string& name) {
    static const std::set<std::string> names = as_set(axis_names());
    return names.contains(name);
}

}  // namespace kiln
