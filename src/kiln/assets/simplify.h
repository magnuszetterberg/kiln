#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "kiln/assets/geometry.h"

namespace kiln {

// Takes triangles out of a mesh, a few at a time, by moving vertices onto their neighbors.
// Remembers which vertex went where, so that a mesh can slide from one level to the next. The
// vertices themselves stay as they are.
class Simplifier {
public:
    // The geometry must stay.
    explicit Simplifier(const Geometry& geometry);

    // Goes on until there are only so many indices left, or until the next step would be off by
    // more than most, in meters. Returns how far off the mesh is now.
    float reduce(size_t index_count, float most);
    // The same for a mesh of many separate pieces, which have no neighbors to move to: everything
    // in a small box moves to the same place.
    float merge_close(size_t index_count, float most);

    const std::vector<uint32_t>& indices() const { return indices_; }
    // For each triangle that is left, which one of the whole mesh it was.
    const std::vector<uint32_t>& origins() const { return origins_; }
    // The vertex that each one has moved to since the last call of this, and how far off that was.
    // Those that are still there have their own number.
    struct Move {
        uint32_t target = 0;
        float error = 0.0f;
    };
    std::vector<Move> take_moves();

private:
    static constexpr int kValues = 5;  // the normal, U, and V
    using Values = float[kValues];

    // How far a point is from many planes: x·Ax + 2b·x + c. Counted from the vertex that it belongs
    // to, because floats would be too coarse for a small dent in a large mesh otherwise.
    struct Quadric {
        float xx = 0, yy = 0, zz = 0, xy = 0, xz = 0, yz = 0;
        glm::vec3 b{0.0f};
        float c = 0;

        void add_plane(glm::vec3 normal, float weight);
        void add(const Quadric& other);
        void move(glm::vec3 by);
        float at(glm::vec3 place) const;
    };
    struct Shape {
        Quadric planes;
        float weight = 0;
    };
    // The same for what the surface looks like. Each value is known all over a triangle: it grows
    // along slope, and is offset at the vertex. Both are counted from the values of that vertex.
    struct Look {
        Quadric squares[2];  // of the normal, and of the image
        glm::vec3 slope[kValues] = {};
        float offset[kValues] = {};
        float weight = 0;

        void add(const Look& other);
        void move(glm::vec3 by, const Values& change);
        // Of the normal, and of the image.
        glm::vec2 at(glm::vec3 place, const Values& change) const;
    };
    struct Step {
        uint32_t from = 0;  // both are places
        uint32_t to = 0;
        float error = 0;
    };
    // What a place knows about one next to it.
    struct Neighbor;

    void find_places();
    void measure();
    void find_triangles();
    // The neighbors of a place, or nothing if it has to stay.
    bool look_around(uint32_t place, std::vector<Neighbor>& neighbors) const;
    // To which vertex of the target each vertex of a place goes. False if there is none that fits.
    bool match(uint32_t from, uint32_t to, std::vector<std::pair<uint32_t, uint32_t>>& pairs) const;
    bool turns_over(uint32_t from, uint32_t to) const;
    float error_of(uint32_t from, uint32_t to,
                   std::span<const std::pair<uint32_t, uint32_t>> pairs) const;
    Step best_step(uint32_t place) const;
    size_t take_steps(std::vector<Step>& steps, size_t goal, size_t round, float limit);
    void take(const Step& step, std::span<const std::pair<uint32_t, uint32_t>> pairs);
    void drop_flat();
    void values_between(uint32_t from, uint32_t to, Values& change) const;

    glm::vec3 position(uint32_t vertex) const { return geometry_.vertices[vertex].position; }
    std::span<const uint32_t> triangles_at(uint32_t place) const {
        return {around_.data() + first_[place], first_[place + 1] - first_[place]};
    }

    const Geometry& geometry_;
    std::vector<uint32_t> indices_;
    std::vector<uint32_t> origins_;
    // Vertices with the same position are one place, which has the number of the first of them.
    std::vector<uint32_t> places_;
    std::vector<Shape> shapes_;  // of places
    std::vector<Look> looks_;    // of vertices
    float image_size_ = 1.0f;    // how many meters the image covers, or 0 without one
    std::vector<uint32_t> first_;
    std::vector<uint32_t> around_;  // the triangles at each place, from first_
    std::vector<uint32_t> targets_;
    std::vector<float> errors_;
    std::vector<uint8_t> busy_;
    float error_ = 0.0f;
};

}  // namespace kiln
