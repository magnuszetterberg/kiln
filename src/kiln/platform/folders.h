#pragma once

#include <filesystem>

namespace kiln {

// Where the running program is.
std::filesystem::path program_folder();

// Where the files are that the running program came with. The same folder, except in a macOS app.
std::filesystem::path resources_folder();

// Where programs keep the data of the current user, such as saved games. Empty if unknown.
std::filesystem::path user_data_folder();

// Where programs keep what they can make again, such as compressed images. Empty if unknown.
std::filesystem::path user_cache_folder();

// Where programs are installed that are not found by their name alone. Empty if there is no such
// place.
std::filesystem::path installed_programs_folder();

// Where running programs of the current user keep files that others need to find them.
std::filesystem::path runtime_folder();

// Vulkan for macOS, which has to be next to the programs of a package.
inline constexpr const char* kMoltenVk = "libMoltenVK.dylib";

// What the names of programs end with on this platform.
const char* program_suffix();

}  // namespace kiln
