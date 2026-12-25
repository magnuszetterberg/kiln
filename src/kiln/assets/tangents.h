#pragma once

#include "kiln/assets/geometry.h"

namespace kiln {

// Fills in the tangents that normal maps need, with the method that baking tools use (MikkTSpace).
// Does nothing for a mesh without UVs. Can add vertices where UVs are mirrored.
void make_tangents(Geometry& geometry);

// Makes equal vertices one. Expects one vertex per triangle corner, and replaces the indices.
void merge_vertices(Geometry& geometry);

}  // namespace kiln
