#include "kiln/assets/terrain.h"

#include <meshoptimizer.h>
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

#include "kiln/core/parallel.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr int kMaxPoints = 4097;
constexpr uint32_t kPatchSquares = Terrain::kPatchSquares;

// Each version of a patch leaves out points of the landscape between every 1, 2, 4, and so on.
constexpr uint32_t kSteps = Terrain::kPatchSizes + Terrain::kSimplerPatches;

// How far the ground of one of the smallest patches is from triangles between fewer points.
float simpler_error(const Terrain& terrain, uint32_t patch_x, uint32_t patch_z, uint32_t step) {
    const uint32_t last = terrain.points - 1;
    const uint32_t right_end = std::min((patch_x + 1) * kPatchSquares, last);
    const uint32_t bottom_end = std::min((patch_z + 1) * kPatchSquares, last);
    float error = 0.0f;
    uint32_t top = patch_z * kPatchSquares / step * step;
    while (top < bottom_end) {
        // Points past the edge move onto it, which makes the last squares narrower.
        const uint32_t bottom = std::min(top + step, last);
        uint32_t left = patch_x * kPatchSquares / step * step;
        while (left < right_end) {
            const uint32_t right = std::min(left + step, last);
            const float corners[] = {terrain.height(left, top), terrain.height(right, top),
                                     terrain.height(left, bottom), terrain.height(right, bottom)};
            for (uint32_t z = std::max(top, patch_z * kPatchSquares);
                 z <= std::min(bottom, bottom_end); ++z) {
                const float v = static_cast<float>(z - top) / static_cast<float>(bottom - top);
                for (uint32_t x = std::max(left, patch_x * kPatchSquares);
                     x <= std::min(right, right_end); ++x) {
                    const float u = static_cast<float>(x - left) / static_cast<float>(right - left);
                    // On the triangle of the two that this point is in.
                    const float flat = corners[0] * (1.0f - std::max(u, v)) +
                                       corners[u > v ? 1 : 2] * std::abs(u - v) +
                                       corners[3] * std::min(u, v);
                    error = std::max(error, std::abs(terrain.height(x, z) - flat));
                }
            }
            left = right;
        }
        top = bottom;
    }
    // The light on it is wrong too, even where it is flat.
    const float square = terrain.size.x / static_cast<float>(last);
    return std::max(error, 0.1f * square * static_cast<float>(step));
}

// What is known about the smallest patches, from which that of the larger ones follows.
struct Measured {
    uint16_t low = UINT16_MAX;
    uint16_t high = 0;
    std::array<float, kSteps> errors{};
};

Measured measure(const Terrain& terrain, uint32_t patch_x, uint32_t patch_z) {
    const uint32_t last = terrain.points - 1;
    Measured result;
    for (uint32_t z = patch_z * kPatchSquares; z <= std::min((patch_z + 1) * kPatchSquares, last);
         ++z) {
        for (uint32_t x = patch_x * kPatchSquares;
             x <= std::min((patch_x + 1) * kPatchSquares, last); ++x) {
            const uint16_t height = terrain.heights[size_t{z} * terrain.points + x];
            result.low = std::min(result.low, height);
            result.high = std::max(result.high, height);
        }
    }
    for (uint32_t i = 1; i < kSteps; ++i) {
        // Not less than with more points, so that they can be tried in order.
        result.errors[i] =
            std::max(result.errors[i - 1], simpler_error(terrain, patch_x, patch_z, 1u << i));
    }
    return result;
}

// Adds the triangles of a patch or a block with this many squares along each side, that only uses
// the points between every so many.
void add_patch(std::vector<uint32_t>& indices, uint32_t squares, uint32_t skip) {
    constexpr uint32_t kRow = kPatchSquares + 1;
    const auto add_square = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        indices.insert(indices.end(), {a, c, d, a, d, b});
    };
    for (uint32_t z = 0; z < squares; z += skip) {
        for (uint32_t x = 0; x < squares; x += skip) {
            const uint32_t corner = z * kRow + x;
            add_square(corner, corner + skip, corner + skip * kRow, corner + skip * kRow + skip);
        }
    }
    // A strip that hangs down from every edge hides gaps next to patches with fewer points.
    const auto add_edge = [&](auto point, bool flip) {
        constexpr uint32_t kLower = kRow * kRow;
        for (uint32_t i = 0; i < squares; i += skip) {
            uint32_t from = i;
            uint32_t to = i + skip;
            if (flip) std::swap(from, to);
            add_square(point(from), point(to), kLower + point(from), kLower + point(to));
        }
    };
    add_edge([&](uint32_t i) { return squares * kRow + i; }, false);
    add_edge([](uint32_t i) { return i; }, true);
    add_edge([](uint32_t i) { return i * kRow; }, false);
    add_edge([&](uint32_t i) { return i * kRow + squares; }, true);
}

Geometry make_triangles(uint32_t squares) {
    constexpr size_t kVertices = size_t{2} * (kPatchSquares + 1) * (kPatchSquares + 1);
    // The GPU keeps the last few vertices, so triangles that share some should be close together.
    const auto in_good_order = [](std::vector<uint32_t>& indices) {
        meshopt_optimizeVertexCache(indices.data(), indices.data(), indices.size(), kVertices);
    };
    Geometry patch;
    add_patch(patch.indices, squares, 1);
    in_good_order(patch.indices);
    for (uint32_t i = 0; i < Terrain::kSimplerPatches; ++i) {
        Geometry::Level& level = patch.levels.emplace_back();
        add_patch(level.indices, squares, 2u << i);
        in_good_order(level.indices);
    }
    return patch;
}

}  // namespace

const StructType& terrain_type() {
    static const StructType type =
        StructBuilder<TerrainFile>(
            "terrain",
            "A landscape, stored in a .terrain.json file. Use it as the source of a mesh, and give "
            "the mesh a material. Its images cover the landscape once, with the top toward -Z")
            .field(&TerrainFile::heights, "heights",
                   "Path of a square gray .png. White is high. 16 bits per pixel avoid steps, and "
                   "65, 129, 257, 513, 1025, 2049, or 4097 pixels fit best",
                   {.required = true})
            .field(&TerrainFile::size, "size",
                   "Size in meters. Y is the height of white above black, which is at 0. The "
                   "middle is at 0 in X and Z",
                   {.min = 0.001f})
            .build();
    return type;
}

glm::vec3 Terrain::position(uint32_t x, uint32_t z) const {
    const float last = static_cast<float>(points - 1);
    return {(static_cast<float>(x) / last - 0.5f) * size.x, height(x, z),
            (static_cast<float>(z) / last - 0.5f) * size.z};
}

uint32_t Terrain::across(uint32_t patch_size) const {
    const uint32_t width = kPatchSquares << patch_size;
    return (points - 1 + width - 1) / width;
}

const Terrain::Patch& Terrain::patch(const Place& place) const {
    return patches[place.size][size_t{place.z} * across(place.size) + place.x];
}

Terrain::Box Terrain::box(const Place& place) const {
    const uint32_t width = kPatchSquares << place.size;
    const uint32_t last = points - 1;
    const Patch& found = patch(place);
    const float drop =
        2.0f * static_cast<float>(1u << place.size) * size.x / static_cast<float>(last);
    const glm::vec3 low = position(place.x * width, place.z * width);
    const glm::vec3 high =
        position(std::min((place.x + 1) * width, last), std::min((place.z + 1) * width, last));
    return {{low.x, found.low - drop, low.z}, {high.x, found.high, high.z}};
}

Terrain::Box Terrain::block_box(const Place& place, uint32_t x, uint32_t z) const {
    const uint32_t width = (kPatchSquares / kBlocks) << place.size;
    const uint32_t last = points - 1;
    const uint32_t left = (place.x * kBlocks + x) * width;
    const uint32_t top = (place.z * kBlocks + z) * width;
    const glm::vec3 low = position(std::min(left, last), std::min(top, last));
    const glm::vec3 high = position(std::min(left + width, last), std::min(top + width, last));
    const Box whole = box(place);
    return {{low.x, whole.low.y, low.z}, {high.x, whole.high.y, high.z}};
}

std::vector<Terrain::Place> Terrain::choose_patches(std::span<const Box> eyes,
                                                    float allowed) const {
    std::vector<Place> chosen;
    std::vector<Place> open;
    for (uint32_t z = 0; z < across(kPatchSizes - 1); ++z) {
        for (uint32_t x = 0; x < across(kPatchSizes - 1); ++x) {
            open.push_back({kPatchSizes - 1, x, z});
        }
    }
    while (!open.empty()) {
        const Place place = open.back();
        open.pop_back();
        const Box ground = box(place);
        float nearest = std::numeric_limits<float>::infinity();
        for (const Box& eye : eyes) {
            const glm::vec3 gap =
                glm::max(glm::max(ground.low - eye.high, eye.low - ground.high), glm::vec3(0.0f));
            nearest = std::min(nearest, glm::length(gap));
        }
        if (place.size == 0 || patch(place).errors[0] <= allowed * nearest) {
            chosen.push_back(place);
            continue;
        }
        const uint32_t end = across(place.size - 1);
        for (uint32_t z = place.z * 2; z < std::min(place.z * 2 + 2, end); ++z) {
            for (uint32_t x = place.x * 2; x < std::min(place.x * 2 + 2, end); ++x) {
                open.push_back({place.size - 1, x, z});
            }
        }
    }
    return chosen;
}

void measure_patches(Terrain& terrain) {
    const uint32_t across = terrain.across(0);
    std::vector<Measured> measured(size_t{across} * across);
    parallel_for(measured.size(), [&](size_t i) {
        measured[i] =
            measure(terrain, static_cast<uint32_t>(i % across), static_cast<uint32_t>(i / across));
    });
    for (uint32_t size = 0; size < Terrain::kPatchSizes; ++size) {
        std::vector<Terrain::Patch>& patches = terrain.patches[size];
        patches.assign(size_t{terrain.across(size)} * terrain.across(size),
                       {.low = std::numeric_limits<float>::max()});
        for (uint32_t i = 0; i < measured.size(); ++i) {
            const Measured& part = measured[i];
            Terrain::Patch& patch =
                patches[size_t{i / across >> size} * terrain.across(size) + (i % across >> size)];
            patch.low =
                std::min(patch.low, static_cast<float>(part.low) / 65535.0f * terrain.size.y);
            patch.high =
                std::max(patch.high, static_cast<float>(part.high) / 65535.0f * terrain.size.y);
            for (size_t k = 0; k < patch.errors.size(); ++k) {
                patch.errors[k] = std::max(patch.errors[k], part.errors[size + k]);
            }
        }
    }
}

Result<Terrain> load_terrain(const std::filesystem::path& root, const std::filesystem::path& path) {
    const Result<JsonDocument> loaded = load_json(path);
    if (!loaded.ok()) return loaded.error();
    TerrainFile settings;
    Errors errors;
    read_struct(terrain_type(), &settings, loaded.value().root, loaded.value(), errors);
    if (!errors.empty()) return errors.front();
    const Result<std::string> file = read_file(root / settings.heights);
    if (!file.ok()) return file.error();

    const auto* bytes = reinterpret_cast<const stbi_uc*>(file.value().data());
    const int length = static_cast<int>(std::min(file.value().size(), size_t{INT32_MAX}));
    int width = 0;
    int height = 0;
    int channels = 0;
    const auto fail = [&](const std::string& message, const std::string& hint) {
        return Error{"\"" + settings.heights + "\" " + message, hint, path.generic_string()};
    };
    if (stbi_info_from_memory(bytes, length, &width, &height, &channels) == 0) {
        return fail("cannot be read", "use a gray 16-bit .png");
    }
    if (width != height || width < 2 || width > kMaxPoints) {
        return fail("is " + std::to_string(width) + "x" + std::to_string(height) + " pixels",
                    "use a square image of at most " + std::to_string(kMaxPoints) + " pixels");
    }
    const std::unique_ptr<stbi_us, void (*)(void*)> pixels(
        stbi_load_16_from_memory(bytes, length, &width, &height, &channels, 1), stbi_image_free);
    if (pixels == nullptr) return fail("is damaged", "save it again");
    Terrain terrain;
    terrain.points = static_cast<uint32_t>(width);
    terrain.size = settings.size;
    terrain.heights.assign(pixels.get(), pixels.get() + size_t{terrain.points} * terrain.points);
    measure_patches(terrain);
    return terrain;
}

Geometry make_patch_triangles() {
    return make_triangles(kPatchSquares);
}

Geometry make_block_triangles() {
    return make_triangles(kPatchSquares / Terrain::kBlocks);
}

}  // namespace kiln
