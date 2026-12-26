#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/core/result.h"

namespace kiln {

// A robot from a URDF file, ready to be written into a project.
struct ImportedRobot {
    Json prefab;
    std::map<std::string, Json> materials;               // by their path in the project
    std::map<std::string, std::filesystem::path> files;  // to copy, by their path in the project
    std::vector<std::string> notes;                      // what is different from the URDF file
};

// Links that are fixed to each other become one body, and all others are held by joints. The name
// is used for the folder of its files. A fixed robot does not fall over, because its base is
// static.
Result<ImportedRobot> import_urdf(const std::filesystem::path& file, const std::string& name,
                                  bool fixed_base);

}  // namespace kiln
