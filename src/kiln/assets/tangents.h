#pragma once

#include <cstdint>
#include <vector>

#include "kiln/assets/geometry.h"

namespace kiln {

// Fills in the tangents that normal maps need, with the method that baking tools use (MikkTSpace).
// Does nothing for a mesh without UVs. Can add vertices where UVs are mirrored.
//
// Both functions can keep a number for each vertex. Vertices with different numbers stay apart,
// even if they are equal in everything else.
void make_tangents(Geometry& geometry, std::vector<uint32_t>* numbers = nullptr);

// Makes equal vertices one. Expects one vertex per triangle corner, and replaces the indices.
void merge_vertices(Geometry& geometry, std::vector<uint32_t>* numbers = nullptr);

}  // namespace kiln
