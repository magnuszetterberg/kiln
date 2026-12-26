#pragma once

#include <cstdint>

#include "kiln/assets/texture.h"

namespace kiln {

// Whether images of this size and use take less memory in a compressed format. Small ones stay as
// they are, because they often hold exact colors next to each other.
bool should_compress(uint32_t width, uint32_t height, TextureUse use);

// The same image in the format for its use, made on all cores.
Texture compress(const Texture& texture);

}  // namespace kiln
