#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace kiln {

// Matches the vertex layout in gbuffer.vert and shadow.vert.
struct Vertex {
    glm::vec3 position;
    float u;
    glm::vec3 normal;
    float v;
    // The direction of U on the surface, and 1 or -1 for which side the direction up in the image
    // is on. All zero without UVs.
    glm::vec4 tangent{0.0f};
};
static_assert(sizeof(Vertex) == 48);

// Triangles are counter-clockwise seen from the front.
struct Geometry {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};

// One of builtin_meshes(), each 1 meter in size and centered on the origin. Empty if unknown.
Geometry make_builtin_mesh(const std::string& name);

}  // namespace kiln
