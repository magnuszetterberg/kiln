#include "kiln/assets/levels.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>

#include "kiln/assets/crowds.h"
#include "kiln/assets/simplify.h"
#include "kiln/core/parallel.h"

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

// Which triangle of the whole mesh each triangle of a level was.
using Origins = std::vector<uint32_t>;

const Vertex& vertex_at(const Geometry& geometry, uint32_t index) {
    const size_t own = geometry.vertices.size();
    return index < own ? geometry.vertices[index] : geometry.level_vertices[index - own];
}

// A tree of parts of the surface. Each part is halved along its longest side, until it only has a
// few triangles.
struct Parts {
    std::vector<uint32_t> order;  // the triangles, sorted by part
    struct Part {
        uint32_t first = 0;
        uint32_t count = 0;  // of triangles
        uint32_t end = 0;    // number of the first part that is not in it
        bool is_leaf = false;
    };
    std::vector<Part> parts;
};

Parts split_into_parts(const std::vector<uint32_t>& indices, const Geometry& geometry) {
    constexpr uint32_t kTriangles = kMeshPart / 3;
    const uint32_t count = static_cast<uint32_t>(indices.size() / 3);
    Parts split;
    split.order.resize(count);
    std::vector<glm::vec3> middles(count);
    for (uint32_t i = 0; i < count; ++i) {
        split.order[i] = i;
        for (uint32_t k = 0; k < 3; ++k) {
            middles[i] += vertex_at(geometry, indices[i * 3 + k]).position / 3.0f;
        }
    }
    const auto at = [&](uint32_t i) { return split.order.begin() + static_cast<ptrdiff_t>(i); };
    const auto add = [&](const auto& self, uint32_t first, uint32_t size) -> void {
        const size_t number = split.parts.size();
        split.parts.push_back({first, size, 0, size <= kTriangles});
        if (size <= kTriangles) {
            // In a part, triangles keep their order, which is good for the GPU.
            std::sort(at(first), at(first + size));
        } else {
            glm::vec3 low(INFINITY);
            glm::vec3 high(-INFINITY);
            for (uint32_t i = first; i < first + size; ++i) {
                low = glm::min(low, middles[split.order[i]]);
                high = glm::max(high, middles[split.order[i]]);
            }
            const glm::vec3 wide = high - low;
            const int axis = wide.x >= std::max(wide.y, wide.z) ? 0 : (wide.y >= wide.z ? 1 : 2);
            const uint32_t half = (size + kTriangles - 1) / kTriangles / 2 * kTriangles;
            std::nth_element(
                at(first), at(first + half), at(first + size), [&](uint32_t a, uint32_t b) {
                    return std::pair(middles[a][axis], a) < std::pair(middles[b][axis], b);
                });
            self(self, first, half);
            self(self, first + half, size - half);
        }
        split.parts[number].end = static_cast<uint32_t>(split.parts.size());
    };
    if (count > 0) add(add, 0, count);
    return split;
}

// Sorts triangles so that those that are close to each other follow each other.
void sort_into_parts(std::vector<uint32_t>& indices, const Geometry& geometry) {
    if (indices.size() <= kMeshPart) return;
    const Parts split = split_into_parts(indices, geometry);
    std::vector<uint32_t> sorted;
    sorted.reserve(indices.size());
    for (const uint32_t i : split.order) {
        sorted.insert(sorted.end(), {indices[i * 3], indices[i * 3 + 1], indices[i * 3 + 2]});
    }
    indices = std::move(sorted);
}

// The GPU keeps the last few vertices, so triangles should use the same ones soon after each other.
// Otherwise it computes them again.
void sort_for_gpu(std::span<uint32_t> indices) {
    std::vector<uint32_t> used(indices.begin(), indices.end());
    std::sort(used.begin(), used.end());
    used.erase(std::unique(used.begin(), used.end()), used.end());
    for (uint32_t& index : indices) {
        index =
            static_cast<uint32_t>(std::lower_bound(used.begin(), used.end(), index) - used.begin());
    }
    meshopt_optimizeVertexCache(indices.data(), indices.data(), indices.size(), used.size());
    for (uint32_t& index : indices) index = used[index];
}

// For meshes without regions.
void sort_all_for_gpu(Geometry& geometry) {
    const auto sort = [&](std::vector<uint32_t>& indices) {
        sort_into_parts(indices, geometry);
        for (size_t first = 0; first < indices.size(); first += kMeshPart) {
            const size_t count = std::min<size_t>(kMeshPart, indices.size() - first);
            sort_for_gpu(std::span(indices).subspan(first, count));
        }
    };
    sort(geometry.indices);
    for (Geometry::Level& level : geometry.levels) sort(level.indices);
}

// Finds the same regions of the surface in all levels, and sorts all triangles by them. The origins
// are those of each level.
void add_regions(Geometry& geometry, const std::vector<Origins>& origins) {
    if (geometry.indices.size() < 2 * kMeshPart) return;
    const Parts split = split_into_parts(geometry.indices, geometry);
    std::vector<uint32_t> leaf_of(split.order.size());
    std::vector<uint32_t> leaves;
    for (uint32_t number = 0; number < split.parts.size(); ++number) {
        const Parts::Part& part = split.parts[number];
        geometry.regions.push_back({part.end});
        if (!part.is_leaf) continue;
        for (uint32_t i = part.first; i < part.first + part.count; ++i) {
            leaf_of[split.order[i]] = number;
        }
        leaves.push_back(number);
    }
    const size_t across = geometry.levels.size() + 1;
    geometry.region_levels.resize(geometry.regions.size() * across);
    const auto region = [&](size_t number, size_t level) -> Geometry::RegionLevel& {
        return geometry.region_levels[number * across + level];
    };
    parallel_for(across, [&](size_t level) {
        std::vector<uint32_t>& indices =
            level == 0 ? geometry.indices : geometry.levels[level - 1].indices;
        const auto origin = [&](size_t triangle) {
            return level == 0 ? static_cast<uint32_t>(triangle) : origins[level - 1][triangle];
        };
        const size_t count = indices.size() / 3;
        for (size_t i = 0; i < count; ++i) region(leaf_of[origin(i)], level).count += 3;
        uint32_t next = 0;
        std::vector<uint32_t> places(geometry.regions.size());
        for (const uint32_t leaf : leaves) {
            region(leaf, level).first = places[leaf] = next;
            next += region(leaf, level).count;
        }
        std::vector<uint32_t> sorted(indices.size());
        for (size_t i = 0; i < count; ++i) {
            uint32_t& place = places[leaf_of[origin(i)]];
            for (size_t k = 0; k < 3; ++k) sorted[place++] = indices[i * 3 + k];
        }
        indices = std::move(sorted);
        for (const uint32_t leaf : leaves) {
            Geometry::RegionLevel& one = region(leaf, level);
            sort_for_gpu(std::span(indices).subspan(one.first, one.count));
            one.low = glm::vec3(INFINITY);
            one.high = glm::vec3(-INFINITY);
            for (uint32_t i = one.first; i < one.first + one.count; ++i) {
                const glm::vec3 place = geometry.vertices[indices[i]].position;
                one.low = glm::min(one.low, place);
                one.high = glm::max(one.high, place);
            }
        }
    });
    for (size_t number = geometry.regions.size(); number-- > 0;) {
        const size_t left = number + 1;
        const bool is_leaf = geometry.regions[number].end == left;
        const size_t right = is_leaf ? left : geometry.regions[left].end;
        for (size_t level = 0; level < across; ++level) {
            Geometry::RegionLevel& one = region(number, level);
            if (!is_leaf) {
                const Geometry::RegionLevel& a = region(left, level);
                const Geometry::RegionLevel& b = region(right, level);
                one = {a.first, a.count + b.count, glm::min(a.low, b.low),
                       glm::max(a.high, b.high)};
            } else if (level > 0) {
                one.low = glm::min(one.low, region(number, level - 1).low);
                one.high = glm::max(one.high, region(number, level - 1).high);
            }
        }
    }
}

void add_simpler_shapes(Geometry& geometry) {
    constexpr size_t kMaxLevels = 8;
    // Half of the size of the mesh. Such a level is only used where the mesh is a few pixels wide.
    constexpr float kMaxError = 0.5f;
    const float size = meshopt_simplifyScale(&geometry.vertices[0].position.x,
                                             geometry.vertices.size(), sizeof(Vertex));
    Simplifier simplifier(geometry);
    std::vector<Origins> origins;
    geometry.slides.resize(geometry.vertices.size());
    for (uint32_t i = 0; i < geometry.slides.size(); ++i) geometry.slides[i].target = i;
    uint8_t code = 0;
    while (simplifier.indices().size() > kWorthIt && geometry.levels.size() < kMaxLevels) {
        const size_t before = simplifier.indices().size();
        const size_t target = before / 6 * 3;
        const auto too_many = [&] { return simplifier.indices().size() > before / 10 * 8; };
        simplifier.reduce(target, kMaxError * size);
        // A crowd of separate triangles, such as the needles of a tree, can only be merged by
        // moving points to where others are.
        if (too_many()) simplifier.merge_close(target, kMaxError * size);
        if (too_many() || simplifier.indices().empty()) break;
        const std::vector<Simplifier::Move> moves = simplifier.take_moves();
        float error = 0.0f;
        for (const Simplifier::Move& move : moves) error = std::max(error, move.error);
        // Each level has more error than the one before.
        if (code == UINT8_MAX) break;
        code = std::max(slide_code(error), static_cast<uint8_t>(code + 1));
        // All of them slide at the same time, at the last moment. If each one started as soon as
        // its own error allowed it, most would be there long before the triangles could go.
        for (uint32_t i = 0; i < moves.size(); ++i) {
            if (moves[i].target != i) geometry.slides[i] = {moves[i].target, code};
        }
        geometry.levels.push_back({simplifier.indices(), slide_error(code), 0});
        origins.push_back(simplifier.origins());
    }
    if (geometry.levels.empty()) {
        geometry.slides.clear();
        return;
    }
    add_regions(geometry, origins);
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
    for (Slide& slide : geometry.slides) slide.target = numbers[slide.target];
    numbers.sort(geometry.slides);
    geometry.shapes.take_vertices(numbers.old());
}

}  // namespace

void add_levels(Geometry& geometry) {
    geometry.levels.clear();
    geometry.level_vertices.clear();
    geometry.slides.clear();
    geometry.regions.clear();
    geometry.region_levels.clear();
    if (geometry.indices.size() <= kWorthIt) {
        sort_all_for_gpu(geometry);
        return;
    }
    Geometry crowd = geometry;
    add_crowd_levels(crowd);
    add_simpler_shapes(geometry);
    const float size = meshopt_simplifyScale(&geometry.vertices[0].position.x,
                                             geometry.vertices.size(), sizeof(Vertex));
    if (cost(crowd, size) < cost(geometry, size)) geometry = std::move(crowd);
    if (geometry.regions.empty()) sort_all_for_gpu(geometry);
    if (!geometry.levels.empty()) sort_vertices(geometry);
}

}  // namespace kiln
