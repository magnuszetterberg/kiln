#pragma once

#include <string>
#include <vector>

namespace kiln {

inline constexpr int kMaxGamepads = 4;

// Everything that can be held down: keys, mouse buttons, and gamepad buttons such as "pad1_a".
const std::vector<std::string>& key_names();
// Everything that has a position, such as "pad1_left_x".
const std::vector<std::string>& axis_names();

bool is_key(const std::string& name);
bool is_axis(const std::string& name);

// The buttons and axes of a gamepad without its number, in the order used by GLFW and SDL.
const std::vector<std::string>& gamepad_buttons();
const std::vector<std::string>& gamepad_axes();
// "pad1_a" for the first gamepad (number 0) and "a".
std::string gamepad_name(int number, const std::string& part);

}  // namespace kiln
