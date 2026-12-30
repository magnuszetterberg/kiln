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

// Which other vertex this one slides to when its mesh gets simpler, and until then its triangles
// become flat. Has its own number, and no error, if it is there in all levels.
struct Slide {
    uint32_t target = 0;
    // Stands for the error of the first level without it, see slide_error(). It is there where so
    // much is allowed, in meters, and starts at kSlideStart of that.
    uint32_t code = 0;
};

// Must match vertices.glsl.
constexpr float kSlideStart = 0.8f;

// Errors only have 8 bits on the GPU. Code 0 is no error. See vertices.glsl.
float slide_error(uint8_t code);
// The first one that is not below this error, and at least 1.
uint8_t slide_code(float error);

// Meshes with many triangles can be culled in parts with this many indices.
constexpr uint32_t kMeshPart = 3 * 1024;

// How one blend shape moves one vertex at full weight. The numbers are packed as half floats, which
// are exact enough for changes. Matches deform.comp.
struct ShapeMove {
    ShapeMove() = default;
    ShapeMove(uint32_t shape, glm::vec3 position, glm::vec3 normal);
    glm::vec3 position() const;
    glm::vec3 normal() const;  // what is added to it

    uint32_t shape = 0;
    uint32_t packed[3] = {};
};
static_assert(sizeof(ShapeMove) == 16);

// Other forms that a mesh can take, such as a smile. Most only move a few vertices, and the others
// are not stored.
struct BlendShapes {
    std::vector<std::string> names;
    std::vector<float> rest;  // the weight that each has in the file
    // Those of vertex i are from first[i] to first[i + 1].
    std::vector<uint32_t> first;
    std::vector<ShapeMove> moves;

    // The moves for other vertices, where each one is a copy of the given one of these.
    void take_vertices(const std::vector<uint32_t>& from);
};

// Triangles are counter-clockwise seen from the front.
struct Geometry {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<VertexSkin> skin;  // one for each vertex, or empty
    BlendShapes shapes;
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
    // One for each vertex, or empty if levels cannot slide into each other.
    std::vector<Slide> slides;

    // A part of the surface, which can have another level than its neighbors: their vertices slide
    // to the same places. The first region is the whole mesh. Each has either none or two others in
    // it, which follow it in the list. Small meshes have no regions.
    struct Region {
        uint32_t end = 0;  // number of the first one that is not in it
    };
    // What a region is in one level.
    struct RegionLevel {
        uint32_t first = 0;  // of its indices, counted from the first of the level
        uint32_t count = 0;
        // Around it, in this level and in all better ones.
        glm::vec3 low{0.0f};
        glm::vec3 high{0.0f};
    };
    std::vector<Region> regions;
    // For each region, first the whole mesh, and then each level.
    std::vector<RegionLevel> region_levels;
};

// One of builtin_meshes(), each 1 meter in size and centered on the origin. Empty if unknown.
Geometry make_builtin_mesh(const std::string& name);

}  // namespace kiln
