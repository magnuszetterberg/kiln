#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

// Runs another program until it ends, and returns its exit code. Without a folder in its name, it
// is looked for where the system looks for programs. What it prints goes into the file.
Result<int> run_program(const std::filesystem::path& program,
                        const std::vector<std::string>& arguments,
                        const std::filesystem::path& output);

}  // namespace kiln
