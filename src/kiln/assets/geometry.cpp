#include "kiln/assets/geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>

#include "kiln/assets/tangents.h"

namespace kiln {
namespace {

// A 1x1 square around center. The normal is cross(right, up).
void add_square(Geometry& geometry, glm::vec3 center, glm::vec3 right, glm::vec3 up) {
    const uint32_t first = static_cast<uint32_t>(geometry.vertices.size());
    const glm::vec3 normal = glm::cross(right, up);
    for (const glm::vec2 corner :
         {glm::vec2(0, 0), glm::vec2(1, 0), glm::vec2(1, 1), glm::vec2(0, 1)}) {
        const glm::vec3 position = center + right * (corner.x - 0.5f) + up * (corner.y - 0.5f);
        geometry.vertices.push_back({position, corner.x, normal, 1.0f - corner.y});
    }
    for (const uint32_t offset : {0u, 1u, 2u, 0u, 2u, 3u}) {
        geometry.indices.push_back(first + offset);
    }
}

Geometry make_cube() {
    Geometry cube;
    const glm::vec3 x(1, 0, 0);
    const glm::vec3 y(0, 1, 0);
    const glm::vec3 z(0, 0, 1);
    const std::array<std::array<glm::vec3, 2>, 6> sides = {
        {{x, y}, {-x, y}, {-z, y}, {z, y}, {x, -z}, {x, z}}};
    for (const auto& [right, up] : sides) {
        add_square(cube, glm::cross(right, up) * 0.5f, right, up);
    }
    return cube;
}

// Points on a circle. The last one is exactly the first one, because light would shine through even
// the smallest crack between them.
glm::vec2 on_circle(uint32_t segment, uint32_t segments) {
    const float around = static_cast<float>(segment % segments) / static_cast<float>(segments) *
                         glm::two_pi<float>();
    return {std::sin(around), std::cos(around)};
}

Geometry make_sphere() {
    constexpr uint32_t kRings = 32;
    constexpr uint32_t kSegments = 64;
    Geometry sphere;
    for (uint32_t ring = 0; ring <= kRings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(kRings);
        const float polar = v * glm::pi<float>();
        const float width = ring == kRings ? 0.0f : std::sin(polar);
        for (uint32_t segment = 0; segment <= kSegments; ++segment) {
            const float u = static_cast<float>(segment) / static_cast<float>(kSegments);
            const glm::vec2 side = width * on_circle(segment, kSegments);
            const glm::vec3 normal(side.x, std::cos(polar), side.y);
            sphere.vertices.push_back({normal * 0.5f, u, normal, v});
        }
    }
    constexpr uint32_t kRow = kSegments + 1;
    for (uint32_t ring = 0; ring < kRings; ++ring) {
        for (uint32_t segment = 0; segment < kSegments; ++segment) {
            const uint32_t top = ring * kRow + segment;
            const uint32_t bottom = top + kRow;
            if (ring > 0) sphere.indices.insert(sphere.indices.end(), {top, bottom, top + 1});
            if (ring + 1 < kRings) {
                sphere.indices.insert(sphere.indices.end(), {top + 1, bottom, bottom + 1});
            }
        }
    }
    return sphere;
}

// Along Y.
Geometry make_cylinder() {
    constexpr uint32_t kSegments = 48;
    Geometry cylinder;
    const auto direction = [](uint32_t segment) {
        const glm::vec2 side = on_circle(segment, kSegments);
        return glm::vec3(side.x, 0.0f, side.y);
    };
    for (uint32_t segment = 0; segment <= kSegments; ++segment) {
        const glm::vec3 normal = direction(segment);
        const float u = static_cast<float>(segment) / static_cast<float>(kSegments);
        for (const float y : {0.5f, -0.5f}) {
            cylinder.vertices.push_back(
                {normal * 0.5f + glm::vec3(0.0f, y, 0.0f), u, normal, 0.5f - y});
        }
        if (segment == kSegments) break;
        const uint32_t top = segment * 2;
        for (const uint32_t offset : {0u, 1u, 2u, 2u, 1u, 3u}) {
            cylinder.indices.push_back(top + offset);
        }
    }
    for (const float side : {1.0f, -1.0f}) {
        const auto middle = static_cast<uint32_t>(cylinder.vertices.size());
        const glm::vec3 normal(0.0f, side, 0.0f);
        cylinder.vertices.push_back({normal * 0.5f, 0.5f, normal, 0.5f});
        for (uint32_t segment = 0; segment <= kSegments; ++segment) {
            const glm::vec3 edge = direction(segment) * 0.5f;
            cylinder.vertices.push_back(
                {edge + normal * 0.5f, 0.5f + edge.x, normal, 0.5f + edge.z * side});
            if (segment == kSegments) break;
            const uint32_t next = middle + 1 + segment;
            cylinder.indices.insert(cylinder.indices.end(), {middle, side > 0.0f ? next : next + 1,
                                                             side > 0.0f ? next + 1 : next});
        }
    }
    return cylinder;
}

// Codes are steps of a scale that doubles 32 times.
constexpr float kErrorSteps = 8.0f;
constexpr float kMiddleCode = 128.0f;

}  // namespace

float slide_error(uint8_t code) {
    return code == 0 ? 0.0f : std::exp2((static_cast<float>(code) - kMiddleCode) / kErrorSteps);
}

uint8_t slide_code(float error) {
    const float code = std::log2(std::max(error, 1e-10f)) * kErrorSteps + kMiddleCode;
    int found = static_cast<int>(std::ceil(std::clamp(code, 1.0f, 255.0f)));
    // Rounding can end just below it.
    if (found < 255 && slide_error(static_cast<uint8_t>(found)) < error) ++found;
    return static_cast<uint8_t>(found);
}

ShapeMove::ShapeMove(uint32_t number, glm::vec3 position, glm::vec3 normal)
    : shape(number),
      packed{glm::packHalf2x16({position.x, position.y}), glm::packHalf2x16({position.z, normal.x}),
             glm::packHalf2x16({normal.y, normal.z})} {}

glm::vec3 ShapeMove::position() const {
    return {glm::unpackHalf2x16(packed[0]), glm::unpackHalf2x16(packed[1]).x};
}

glm::vec3 ShapeMove::normal() const {
    return {glm::unpackHalf2x16(packed[1]).y, glm::unpackHalf2x16(packed[2])};
}

void BlendShapes::take_vertices(const std::vector<uint32_t>& from) {
    if (names.empty()) return;
    std::vector<uint32_t> new_first = {0};
    std::vector<ShapeMove> new_moves;
    new_first.reserve(from.size() + 1);
    new_moves.reserve(moves.size());
    for (const uint32_t vertex : from) {
        new_moves.insert(new_moves.end(), moves.begin() + first[vertex],
                         moves.begin() + first[vertex + 1]);
        new_first.push_back(static_cast<uint32_t>(new_moves.size()));
    }
    first = std::move(new_first);
    moves = std::move(new_moves);
}

Geometry make_builtin_mesh(const std::string& name) {
    Geometry mesh;
    if (name == "cube") mesh = make_cube();
    if (name == "sphere") mesh = make_sphere();
    if (name == "cylinder") mesh = make_cylinder();
    if (name == "plane") add_square(mesh, glm::vec3(0.0f), {1, 0, 0}, {0, 0, -1});
    make_tangents(mesh);
    return mesh;
}

}  // namespace kiln
