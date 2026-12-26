#pragma once

#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <string>
#include <vector>

#include "kiln/assets/model.h"
#include "kiln/core/result.h"
#include "kiln/scene/struct_type.h"

namespace kiln {

inline constexpr const char* kTerrainSuffix = ".terrain.json";

// A landscape made from a gray image, stored in a .terrain.json file.
struct TerrainFile {
    std::string heights;
    glm::vec3 size{1000.0f, 100.0f, 1000.0f};
};
const StructType& terrain_type();

// Heights in meters on a square grid, row by row from -Z to +Z.
struct Terrain {
    uint32_t points = 0;  // along each side
    glm::vec3 size{0.0f};
    std::vector<float> heights;

    float height(uint32_t x, uint32_t z) const { return heights[size_t{z} * points + x]; }
    glm::vec3 position(uint32_t x, uint32_t z) const;
};

// The path of the image is relative to the project, which is the root.
Result<Terrain> load_terrain(const std::filesystem::path& root, const std::filesystem::path& path);

// Square parts, each with several levels of detail for different distances. Triangles split each
// square of the grid between its -X -Z corner and its +X +Z corner.
Model make_terrain_model(const Terrain& terrain);

}  // namespace kiln
