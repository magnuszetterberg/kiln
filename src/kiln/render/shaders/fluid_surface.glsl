// How flowing water is drawn. See fluid_surface.cpp.
struct FluidLook {
    vec4 corner_cell;    // of the grid in the world, and the size of a cell
    vec4 color_clarity;
    vec4 size_ahead;     // of the grid, and for how many seconds drops go on until the next step
    vec4 more;  // x: radius of a drop, y: how many looks there are, z: seconds between pictures, w: how thick a drop is
};
layout(set = 0, binding = 40, std430) readonly buffer FluidLooks { FluidLook looks[]; };
