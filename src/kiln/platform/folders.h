#pragma once

#include <filesystem>

namespace kiln {

// Where the running program is.
std::filesystem::path program_folder();

// Where programs keep the data of the current user, such as saved games. Empty if unknown.
std::filesystem::path user_data_folder();

// What the names of programs end with on this platform.
const char* program_suffix();

}  // namespace kiln
