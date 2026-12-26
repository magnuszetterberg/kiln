#include "kiln/assets/terrain.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr int kMaxPoints = 4097;
// Squares along each side of a part.
constexpr uint32_t kPartSquares = 64;
// Each level leaves out half of the points of the one before.
constexpr uint32_t kLevels = 4;
// Distance at which the second level takes over, in part sizes. Doubles with every level.
constexpr float kFirstRange = 2.5f;

glm::vec3 normal_at(const Terrain& terrain, uint32_t x, uint32_t z) {
    const uint32_t last = terrain.points - 1;
    const glm::vec3 along_x =
        terrain.position(std::min(x + 1, last), z) - terrain.position(x > 0 ? x - 1 : 0, z);
    const glm::vec3 along_z =
        terrain.position(x, std::min(z + 1, last)) - terrain.position(x, z > 0 ? z - 1 : 0);
    return glm::normalize(glm::cross(along_z, along_x));
}

// Leaves out points between every so many. Its edges fit together with those of its neighbors.
Geometry::Level simpler_part(const Geometry& part, uint32_t across, uint32_t deep, uint32_t skip,
                             float square) {
    const uint32_t row = across + 1;
    const auto height = [&](uint32_t x, uint32_t z) {
        return part.vertices[z * row + x].position.y;
    };
    Geometry::Level level;
    for (uint32_t z = 0; z < deep; z += skip) {
        for (uint32_t x = 0; x < across; x += skip) {
            const uint32_t right = std::min(x + skip, across);
            const uint32_t end = std::min(z + skip, deep);
            const uint32_t a = z * row + x, b = z * row + right;
            const uint32_t c = end * row + x, d = end * row + right;
            level.indices.insert(level.indices.end(), {a, c, d, a, d, b});
            for (uint32_t j = z; j <= end; ++j) {
                for (uint32_t i = x; i <= right; ++i) {
                    const float u = static_cast<float>(i - x) / static_cast<float>(right - x);
                    const float v = static_cast<float>(j - z) / static_cast<float>(end - z);
                    // On the triangle of the two that this point is in.
                    const float corner = u > v ? height(right, z) : height(x, end);
                    const float flat = height(x, z) * (1.0f - std::max(u, v)) +
                                       corner * std::abs(u - v) +
                                       height(right, end) * std::min(u, v);
                    level.error = std::max(level.error, std::abs(height(i, j) - flat));
                }
            }
        }
    }
    // The light on it is wrong too, even where it is flat.
    level.error = std::max(level.error, 0.1f * square * static_cast<float>(skip));
    return level;
}

std::shared_ptr<const Geometry> make_part(const Terrain& terrain, uint32_t first_x,
                                          uint32_t first_z, uint32_t step) {
    const uint32_t last = terrain.points - 1;
    // The last parts can be narrower. Points past the edge move onto it.
    const uint32_t across = (std::min(kPartSquares, last - first_x) + step - 1) / step;
    const uint32_t deep = (std::min(kPartSquares, last - first_z) + step - 1) / step;
    auto geometry = std::make_shared<Geometry>();
    std::vector<Vertex>& vertices = geometry->vertices;
    const auto add_point = [&](uint32_t x, uint32_t z, float lower) {
        x = std::min(first_x + x * step, last);
        z = std::min(first_z + z * step, last);
        Vertex vertex;
        vertex.position = terrain.position(x, z) - glm::vec3(0.0f, lower, 0.0f);
        vertex.normal = normal_at(terrain, x, z);
        vertex.u = static_cast<float>(x) / static_cast<float>(last);
        vertex.v = static_cast<float>(z) / static_cast<float>(last);
        const glm::vec3 right(1.0f, 0.0f, 0.0f);
        vertex.tangent =
            glm::vec4(glm::normalize(right - vertex.normal * glm::dot(right, vertex.normal)), 1.0f);
        vertices.push_back(vertex);
    };
    const auto add_square = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        geometry->indices.insert(geometry->indices.end(), {a, c, d, a, d, b});
    };
    for (uint32_t z = 0; z <= deep; ++z) {
        for (uint32_t x = 0; x <= across; ++x) add_point(x, z, 0.0f);
    }
    const uint32_t row = across + 1;
    for (uint32_t z = 0; z < deep; ++z) {
        for (uint32_t x = 0; x < across; ++x) {
            const uint32_t corner = z * row + x;
            add_square(corner, corner + 1, corner + row, corner + row + 1);
        }
    }
    // The levels of the landscape follow the camera. Light probes need simple ones up close.
    const float square = static_cast<float>(step) * terrain.size.x / static_cast<float>(last);
    for (uint32_t skip = 2; skip <= kPartSquares / 4; skip *= 2) {
        if (across < 2 * skip || deep < 2 * skip) break;
        geometry->levels.push_back(simpler_part(*geometry, across, deep, skip, square));
    }
    // A strip that hangs down from every edge hides gaps next to parts with another level.
    const float drop = 2.0f * static_cast<float>(step) * terrain.size.x / static_cast<float>(last);
    const auto add_edge = [&](uint32_t count, auto point, bool flip) {
        const uint32_t first = static_cast<uint32_t>(vertices.size());
        for (uint32_t i = 0; i <= count; ++i) {
            const glm::uvec2 place = point(i);
            add_point(place.x, place.y, drop);
            if (i == 0) continue;
            const uint32_t top = place.y * row + place.x;
            const glm::uvec2 before = point(i - 1);
            const uint32_t top_before = before.y * row + before.x;
            if (flip) {
                add_square(top, top_before, first + i, first + i - 1);
            } else {
                add_square(top_before, top, first + i - 1, first + i);
            }
        }
    };
    add_edge(across, [&](uint32_t i) { return glm::uvec2(i, deep); }, false);
    add_edge(across, [&](uint32_t i) { return glm::uvec2(i, 0); }, true);
    add_edge(deep, [&](uint32_t i) { return glm::uvec2(0, i); }, false);
    add_edge(deep, [&](uint32_t i) { return glm::uvec2(across, i); }, true);
    return geometry;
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
    terrain.heights.resize(size_t{terrain.points} * terrain.points);
    for (size_t i = 0; i < terrain.heights.size(); ++i) {
        terrain.heights[i] = static_cast<float>(pixels.get()[i]) / 65535.0f * settings.size.y;
    }
    return terrain;
}

Model make_terrain_model(const Terrain& terrain) {
    Model model;
    model.materials.emplace_back();
    const uint32_t last = terrain.points - 1;
    const float part_size =
        terrain.size.x * static_cast<float>(kPartSquares) / static_cast<float>(last);
    for (uint32_t z = 0; z < last; z += kPartSquares) {
        for (uint32_t x = 0; x < last; x += kPartSquares) {
            const glm::vec3 center = terrain.position(std::min(x + kPartSquares / 2, last),
                                                      std::min(z + kPartSquares / 2, last));
            float near = 0.0f;
            for (uint32_t level = 0; level < kLevels; ++level) {
                Model::Part part;
                part.geometry = make_part(terrain, x, z, 1u << level);
                part.center = center;
                part.near = near;
                part.far = level + 1 == kLevels
                               ? std::numeric_limits<float>::infinity()
                               : kFirstRange * static_cast<float>(1u << level) * part_size;
                near = part.far;
                model.parts.push_back(std::move(part));
            }
        }
    }
    return model;
}

}  // namespace kiln
