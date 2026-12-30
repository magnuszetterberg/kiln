#pragma once

#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <vector>

#include "kiln/render/culling.h"
#include "kiln/render/mesh_store.h"

namespace kiln {

// Large meshes are seen from very different distances at once: a cliff can start in front of the
// camera and end at the horizon. So each region of them has its own level.

// Triangles of one level that follow each other.
struct ShownRegion {
    uint32_t first_index = 0;  // in the buffer
    uint32_t index_count = 0;
    uint8_t level = 0;    // counted from the best one that is there
    bool slides = false;  // whether any vertex may be on its way to the next level
    Sphere sphere;        // around it
    float distance = 0.0f;
};

// With so few indices, one draw is faster than several smaller ones.
constexpr uint32_t kFewIndices = 3 * 2048;

struct RegionView {
    const CullView& view;
    // How large errors may be for each meter of distance.
    float per_meter = 0.0f;
    // Whether what else decides can see something, or empty.
    std::function<bool(const Sphere&)> test;
};

// Finds the regions that a view can see, in the order in which they are in the buffer. Returns
// false if one draw of the whole mesh is just as good, because all of it has the same level.
bool find_regions(const MeshRange& mesh, const glm::mat4& world, float reach,
                  const RegionView& from, std::vector<ShownRegion>& found);

}  // namespace kiln
