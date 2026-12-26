#pragma once

#include "kiln/assets/geometry.h"

namespace kiln {

// Fills in the levels of a mesh of many separate pieces, such as a tuft of grass or the needles of
// a tree: simplifies each piece, then leaves out more and more of them, and widens the others so
// that it stays as dense. Leaves the mesh without levels if it is not such a mesh.
void add_crowd_levels(Geometry& geometry);

}  // namespace kiln
