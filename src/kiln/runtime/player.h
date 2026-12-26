#pragma once

#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

namespace kiln {

// What `kiln export` makes is a copy of the player, next to this folder with the game's files.
inline constexpr const char* kGameFolder = "game";

// Plays an exported game, and returns the exit code of the program. Saved values go to their own
// folder below `saves`, because the game itself may be installed where it cannot write.
int run_player(const std::vector<std::string>& arguments, const std::filesystem::path& game,
               const std::filesystem::path& saves, std::ostream& out, std::ostream& err);

// The name of a game as it can be used for files: lowercase letters, digits, and dashes.
std::string file_name_of(const std::string& game);

}  // namespace kiln
