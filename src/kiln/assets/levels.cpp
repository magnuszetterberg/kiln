#include "kiln/assets/levels.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "kiln/assets/crowds.h"

namespace kiln {

namespace {

// Below this many indices, drawing all of a mesh costs nothing.
constexpr size_t kWorthIt = 3 * 300;

// How many triangles a mesh needs at all distances, each time twice as far away as before.
size_t cost(const Geometry& geometry, float size) {
    size_t total = 0;
    for (float allowed = 0.001f * size; allowed < size; allowed *= 2.0f) {
        size_t count = geometry.indices.size();
        for (const Geometry::Level& level : geometry.levels) {
            if (level.error < allowed) count = level.indices.size();
        }
        total += count;
    }
    return total;
}

// Moves triangles that are close to each other into the same part. Otherwise, parts can be long
// bands all around the mesh. In a part, triangles keep their order, which is good for the GPU.
void sort_into_parts(std::vector<uint32_t>& indices, const Geometry& geometry) {
    constexpr size_t kTriangles = kMeshPart / 3;
    const size_t count = indices.size() / 3;
    if (count <= kTriangles) return;
    std::vector<glm::vec3> middles(count);
    std::vector<uint32_t> order(count);
    for (size_t i = 0; i < count; ++i) {
        order[i] = static_cast<uint32_t>(i);
        for (size_t k = 0; k < 3; ++k) {
            const size_t index = indices[i * 3 + k];
            const size_t own = geometry.vertices.size();
            const Vertex& vertex =
                index < own ? geometry.vertices[index] : geometry.level_vertices[index - own];
            middles[i] += vertex.position / 3.0f;
        }
    }
    // Halves the longest side again and again, but only between parts.
    std::vector<std::pair<size_t, size_t>> open = {{0, count}};
    while (!open.empty()) {
        const auto [first, end] = open.back();
        open.pop_back();
        const auto begin = order.begin();
        const auto at = [&](size_t i) { return begin + static_cast<ptrdiff_t>(i); };
        if (end - first <= kTriangles) {
            std::sort(at(first), at(end));
            continue;
        }
        glm::vec3 low(INFINITY);
        glm::vec3 high(-INFINITY);
        for (size_t i = first; i < end; ++i) {
            low = glm::min(low, middles[order[i]]);
            high = glm::max(high, middles[order[i]]);
        }
        const glm::vec3 size = high - low;
        const int axis = size.x >= std::max(size.y, size.z) ? 0 : (size.y >= size.z ? 1 : 2);
        const size_t parts = (end - first + kTriangles - 1) / kTriangles;
        const size_t middle = first + parts / 2 * kTriangles;
        std::nth_element(at(first), at(middle), at(end), [&](uint32_t a, uint32_t b) {
            return std::pair(middles[a][axis], a) < std::pair(middles[b][axis], b);
        });
        open.emplace_back(first, middle);
        open.emplace_back(middle, end);
    }
    std::vector<uint32_t> sorted;
    sorted.reserve(indices.size());
    for (const uint32_t i : order) {
        sorted.insert(sorted.end(), {indices[i * 3], indices[i * 3 + 1], indices[i * 3 + 2]});
    }
    indices = std::move(sorted);
}

void add_simpler_shapes(Geometry& geometry) {
    constexpr size_t kMaxLevels = 5;
    constexpr float kShare = 0.4f;
    // Half of the size of the mesh. Such a level is only used where the mesh is a few pixels wide.
    constexpr float kMaxError = 0.5f;
    const float* const positions = &geometry.vertices[0].position.x;
    const float size = meshopt_simplifyScale(positions, geometry.vertices.size(), sizeof(Vertex));
    // U, the normal, and V follow each other in memory. Changes of UV count less, because images
    // often repeat many times.
    static_assert(offsetof(Vertex, v) - offsetof(Vertex, u) == 4 * sizeof(float));
    constexpr float kWeights[] = {0.1f, 0.5f, 0.5f, 0.5f, 0.1f};
    float error = 0.0f;
    const std::vector<uint32_t>* last = &geometry.indices;
    while (last->size() > kWorthIt && geometry.levels.size() < kMaxLevels) {
        Geometry::Level level;
        level.indices.resize(last->size());
        const size_t target =
            static_cast<size_t>(static_cast<float>(last->size()) * kShare) / 3 * 3;
        float step = 0.0f;
        size_t count = meshopt_simplifyWithAttributes(
            level.indices.data(), last->data(), last->size(), positions, geometry.vertices.size(),
            sizeof(Vertex), &geometry.vertices[0].u, sizeof(Vertex), kWeights, std::size(kWeights),
            nullptr, target, kMaxError, meshopt_SimplifyErrorClamped | meshopt_SimplifyPrune,
            &step);
        const auto too_many = [&] {
            return count == 0 ||
                   static_cast<float>(count) > 0.8f * static_cast<float>(last->size());
        };
        // A crowd of separate triangles, such as the needles of a tree, can only be merged by
        // moving points to where others are.
        if (too_many()) {
            count = meshopt_simplifySloppy(level.indices.data(), last->data(), last->size(),
                                           positions, geometry.vertices.size(), sizeof(Vertex),
                                           nullptr, target, kMaxError, &step);
        }
        if (too_many()) break;
        level.indices.resize(count);
        meshopt_optimizeVertexCache(level.indices.data(), level.indices.data(), count,
                                    geometry.vertices.size());
        // Each level starts from the one before, so their errors add up.
        error += step * size;
        level.error = error;
        geometry.levels.push_back(std::move(level));
        last = &geometry.levels.back().indices;
    }
}

// Gives numbers to vertices in the order in which levels need them, from the simplest one.
class NewNumbers {
public:
    explicit NewNumbers(size_t count) : numbers_(count, kNone) {}

    void add(uint32_t old) {
        if (numbers_[old] == kNone) numbers_[old] = next_++;
    }
    void add_rest() {
        for (uint32_t i = 0; i < numbers_.size(); ++i) add(i);
    }
    uint32_t count() const { return next_; }
    uint32_t operator[](uint32_t old) const { return numbers_[old]; }
    // Which old number each new one had.
    std::vector<uint32_t> old() const {
        std::vector<uint32_t> old(numbers_.size());
        for (uint32_t i = 0; i < numbers_.size(); ++i) old[numbers_[i]] = i;
        return old;
    }

    template <typename T>
    void sort(std::vector<T>& list) const {
        if (list.empty()) return;
        std::vector<T> sorted(list.size());
        for (size_t i = 0; i < list.size(); ++i) sorted[numbers_[i]] = list[i];
        list = std::move(sorted);
    }

private:
    static constexpr uint32_t kNone = UINT32_MAX;
    std::vector<uint32_t> numbers_;
    uint32_t next_ = 0;
};

void sort_vertices(Geometry& geometry) {
    const uint32_t own = static_cast<uint32_t>(geometry.vertices.size());
    const uint32_t others = static_cast<uint32_t>(geometry.level_vertices.size());
    // Levels either have vertices of their own, or those of the whole mesh.
    const uint32_t first = others > 0 ? own : 0;
    NewNumbers numbers(others > 0 ? others : own);
    for (size_t i = geometry.levels.size(); i-- > 0;) {
        Geometry::Level& level = geometry.levels[i];
        for (const uint32_t index : level.indices) numbers.add(index - first);
        level.vertex_count = numbers.count();
    }
    if (others == 0) {
        for (const uint32_t index : geometry.indices) numbers.add(index);
    }
    numbers.add_rest();
    for (Geometry::Level& level : geometry.levels) {
        for (uint32_t& index : level.indices) index = first + numbers[index - first];
    }
    if (others > 0) {
        numbers.sort(geometry.level_vertices);
        return;
    }
    for (uint32_t& index : geometry.indices) index = numbers[index];
    numbers.sort(geometry.vertices);
    numbers.sort(geometry.skin);
    geometry.shapes.take_vertices(numbers.old());
}

}  // namespace

void add_levels(Geometry& geometry) {
    geometry.levels.clear();
    geometry.level_vertices.clear();
    if (geometry.indices.size() <= kWorthIt) return;
    Geometry crowd = geometry;
    add_crowd_levels(crowd);
    add_simpler_shapes(geometry);
    const float size = meshopt_simplifyScale(&geometry.vertices[0].position.x,
                                             geometry.vertices.size(), sizeof(Vertex));
    if (cost(crowd, size) < cost(geometry, size)) geometry = std::move(crowd);
    for (Geometry::Level& level : geometry.levels) sort_into_parts(level.indices, geometry);
    if (!geometry.levels.empty()) sort_vertices(geometry);
}

}  // namespace kiln
