// See-through surfaces at each pixel, as linked lists. The first entry of heads counts all
// fragments, and the others hold the last fragment of each pixel, or 0. Must match renderer.cpp.
struct Fragment {
    uvec2 color;  // half floats, multiplied by the opacity
    float depth;
    uint next;
};
uint head_index(vec2 pixel) {
    return 1 + uint(pixel.y) * uint(frame.target_size.x) + uint(pixel.x);
}
