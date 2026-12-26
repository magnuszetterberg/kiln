#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <string>
#include <vector>

#include "kiln/assets/geometry.h"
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

// Heights on a square grid, row by row from -Z to +Z. It is drawn in square patches that all use
// the same small mesh, and only read their heights. Triangles split each square of the grid between
// its -X -Z corner and its +X +Z corner.
struct Terrain {
    // Squares along each side of a patch. Must match geometry.glsl.
    static constexpr uint32_t kPatchSquares = 64;
    // A patch of the next size covers four of this one, with half of the points along each side.
    static constexpr uint32_t kPatchSizes = 4;
    // Versions of a patch that leave out points: every second one, and so on.
    static constexpr uint32_t kSimplerPatches = 4;

    struct Patch {
        float low = 0.0f;
        float high = 0.0f;
        // How far this patch, and then each of its simpler versions, is from the heights in meters.
        std::array<float, kSimplerPatches + 1> errors{};
    };
    struct Place {
        uint32_t size = 0;  // 0 has every point, 1 every second one, and so on
        uint32_t x = 0;     // counted in patches of this size
        uint32_t z = 0;
    };
    struct Box {
        glm::vec3 low{0.0f};
        glm::vec3 high{0.0f};
    };

    uint32_t points = 0;  // along each side
    glm::vec3 size{0.0f};
    std::vector<uint16_t> heights;  // white is the height in size
    std::array<std::vector<Patch>, kPatchSizes> patches;

    float height(uint32_t x, uint32_t z) const {
        return static_cast<float>(heights[size_t{z} * points + x]) / 65535.0f * size.y;
    }
    glm::vec3 position(uint32_t x, uint32_t z) const;
    // How many patches of a size there are along each side.
    uint32_t across(uint32_t patch_size) const;
    const Patch& patch(const Place& place) const;
    // Includes the strips that hang down from the edges.
    Box box(const Place& place) const;
    // Covers the landscape once. Patches can be wrong by as much as is allowed for every meter
    // between them and somebody in a box.
    std::vector<Place> choose_patches(const Box& eye, float allowed) const;
};

// Finds out about all patches. Call when the heights are known.
void measure_patches(Terrain& terrain);

// The path of the image is relative to the project, which is the root.
Result<Terrain> load_terrain(const std::filesystem::path& root, const std::filesystem::path& path);

// The triangles that all patches share, and those of the simpler versions. It has no vertices, as
// the vertex shader turns their numbers into places: first the grid row by row, then the lower ends
// of the strips at the +Z, -Z, -X, and +X edge.
Geometry make_patch_triangles();

}  // namespace kiln
