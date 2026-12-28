#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/core/result.h"

namespace kiln {

struct ImportedBlend {
    Json scene;
    // What looks different from Blender, and why.
    std::vector<std::string> notes;
};

struct BlendOptions {
    // How wide an image made of several can be.
    int largest_image = 2048;
    // Gives painted surfaces images of their own, which takes longer.
    bool detailed = false;
    // Empty looks for Blender where it usually is.
    std::filesystem::path blender;
};

// Lets Blender read its file, and writes the meshes, materials, and images into folders of the
// project that have the given name. Scripts in the file do not run.
Result<ImportedBlend> import_blend(const std::filesystem::path& file,
                                   const std::filesystem::path& project, const std::string& name,
                                   const BlendOptions& options);

}  // namespace kiln
