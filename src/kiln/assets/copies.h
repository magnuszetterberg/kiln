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

// Puts places that are close together next to each other, so that groups of them can be tested at
// once.
void sort_by_place(std::vector<glm::mat4>& places);

std::vector<Copy> load_copies(const std::filesystem::path& path, Errors& errors);

}  // namespace kiln
