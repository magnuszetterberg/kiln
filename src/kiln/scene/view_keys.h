#pragma once

#include <string>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/scene/project.h"

namespace kiln {

// A key that every game has, for the person who looks at it. It belongs to the window, so scripts
// need not know about it.
struct ViewKey {
    const char* name;   // in view_keys of project.json
    const char* key;    // unless the project says otherwise
    const char* label;  // for the list on the screen
};

// In the order of the list on the screen.
const std::vector<ViewKey>& standard_view_keys();

// The keys for each name in this project. A standard key that the project uses for an action of the
// game is left to the game.
NamesByName view_keys(const ProjectSettings& settings);

// Reports names and keys in view_keys that do not exist, and keys that would do two things.
void check_view_keys(const ProjectSettings& settings, const std::string& file, Errors& errors);

}  // namespace kiln
