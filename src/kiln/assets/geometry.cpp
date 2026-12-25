#include "kiln/assets/geometry.h"

#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>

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

Geometry make_sphere() {
    constexpr uint32_t kRings = 32;
    constexpr uint32_t kSegments = 64;
    Geometry sphere;
    for (uint32_t ring = 0; ring <= kRings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(kRings);
        const float polar = v * glm::pi<float>();
        for (uint32_t segment = 0; segment <= kSegments; ++segment) {
            const float u = static_cast<float>(segment) / static_cast<float>(kSegments);
            const float around = u * glm::two_pi<float>();
            const glm::vec3 normal(std::sin(polar) * std::sin(around), std::cos(polar),
                                   std::sin(polar) * std::cos(around));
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

}  // namespace

Geometry make_builtin_mesh(const std::string& name) {
    Geometry mesh;
    if (name == "cube") mesh = make_cube();
    if (name == "sphere") mesh = make_sphere();
    if (name == "plane") add_square(mesh, glm::vec3(0.0f), {1, 0, 0}, {0, 0, -1});
    make_tangents(mesh);
    return mesh;
}

}  // namespace kiln
