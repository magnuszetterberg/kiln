// Pixels of the depth buffer for one of its small copy, along each side.
const int kDepthTile = 4;

// The pixel of a tile that is in the small copy.
ivec2 pixel_of_tile(ivec2 tile) {
    return min(tile * kDepthTile + kDepthTile / 2, ivec2(frame.target_size) - 1);
}
