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

// Which binds of a skeleton move a vertex, and how much. Matches deform.comp.
struct VertexSkin {
    glm::uvec4 binds{0};
    glm::vec4 weights{1.0f, 0.0f, 0.0f, 0.0f};
};
static_assert(sizeof(VertexSkin) == 32);

// Meshes with many triangles can be culled in parts with this many indices.
constexpr uint32_t kMeshPart = 3 * 1024;

// Triangles are counter-clockwise seen from the front.
struct Geometry {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<VertexSkin> skin;  // one for each vertex, or empty
    // The same mesh with fewer triangles, from many to few. See levels.h.
    struct Level {
        std::vector<uint32_t> indices;
        float error = 0.0f;  // how far it is from the whole mesh, in meters
        // This level and all simpler ones only need so many vertices, counted from the first of
        // level_vertices, and then on from the first of the others.
        uint32_t vertex_count = 0;
    };
    std::vector<Level> levels;
    // More vertices that only levels use. Their numbers follow those of the others.
    std::vector<Vertex> level_vertices;
};

// One of builtin_meshes(), each 1 meter in size and centered on the origin. Empty if unknown.
Geometry make_builtin_mesh(const std::string& name);

}  // namespace kiln
