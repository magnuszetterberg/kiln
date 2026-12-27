#pragma once

#include "kiln/assets/geometry.h"

namespace kiln {

// Fills in the levels of a mesh: versions with fewer and fewer triangles, for when it is small in
// the picture. Meshes with few triangles have none. The vertices get another order, so that simple
// levels only need the first ones.
void add_levels(Geometry& geometry);

}  // namespace kiln
