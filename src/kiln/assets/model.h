#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "kiln/assets/geometry.h"
#include "kiln/core/result.h"
#include "kiln/scene/project.h"

namespace kiln {

// The contents of a mesh file, with every object moved to its place. Y is up and units are meters.
struct Model {
    struct Part {
        std::shared_ptr<const Geometry> geometry;
        uint32_t material = 0;  // index into materials
    };
    std::vector<Part> parts;
    std::vector<Material> materials;
};

// File name endings that load_model reads.
const std::vector<std::string>& model_suffixes();

bool is_model_file(const std::filesystem::path& path);

Result<Model> load_model(const std::filesystem::path& path);

}  // namespace kiln
