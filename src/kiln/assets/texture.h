#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

enum class TextureUse {
    kColor,       // sRGB color. Alpha is not used
    kColorAlpha,  // sRGB color with opacity
    kCutout,      // sRGB color, visible where the opacity is high enough
    kData,        // plain numbers, such as roughness
    kNormal,      // directions. Alpha holds how much the directions in smaller versions agree
};

constexpr bool is_color(TextureUse use) {
    return use == TextureUse::kColor || use == TextureUse::kColorAlpha ||
           use == TextureUse::kCutout;
}

// An image with 4 bytes per pixel, and smaller versions of it down to 1x1.
struct Texture {
    uint32_t width = 0;
    uint32_t height = 0;
    TextureUse use = TextureUse::kColor;
    std::vector<std::vector<uint8_t>> levels;
};

// File name endings that load_texture reads.
const std::vector<std::string>& texture_suffixes();

std::shared_ptr<const Texture> make_texture(uint32_t width, uint32_t height,
                                            std::vector<uint8_t> pixels, TextureUse use);
// Decodes the contents of an image file. The name is only used in errors.
Result<std::shared_ptr<const Texture>> decode_texture(std::string_view file, TextureUse use,
                                                      const std::string& name);
Result<std::shared_ptr<const Texture>> load_texture(const std::filesystem::path& path,
                                                    TextureUse use);

}  // namespace kiln
