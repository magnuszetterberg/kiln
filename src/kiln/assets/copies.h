#pragma once

#include <filesystem>
#include <glm/glm.hpp>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/scene/struct_type.h"

namespace kiln {

// Places where one entity shows its mesh, such as all trees of a forest.
struct Copy {
    glm::vec3 position{0.0f};
    float turn = 0.0f;  // degrees around Y
    float size = 1.0f;

    glm::mat4 matrix() const;
};

inline constexpr const char* kCopiesSuffix = ".copies.json";

std::vector<Copy> load_copies(const std::filesystem::path& path, Errors& errors);

}  // namespace kiln
