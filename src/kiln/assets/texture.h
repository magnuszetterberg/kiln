#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

enum class TextureUse {
    kColor,       // sRGB color. Only shaders of games see its alpha
    kColorAlpha,  // sRGB color with opacity
    kCutout,      // sRGB color, visible where the opacity is high enough
    kPicture,     // sRGB color with opacity, which keeps its exact pixels, for UI
    kSurface,     // roughness in green, and metallic in red and blue
    kWeights,     // how much there is of each layer of a material
    kNormal,      // directions. Alpha holds how much the directions in smaller versions agree
};

constexpr bool is_color(TextureUse use) {
    return use == TextureUse::kColor || use == TextureUse::kColorAlpha ||
           use == TextureUse::kCutout || use == TextureUse::kPicture;
}

enum class PixelFormat {
    kRgba8,  // 4 bytes per pixel. The others store blocks of 4 by 4 pixels
    kBc7,    // color and opacity, 1 byte per pixel
    kBc5,    // red and green, 1 byte per pixel
    kBc4,    // red, half a byte per pixel
};

// An image, and smaller versions of it down to 1x1.
struct Texture {
    uint32_t width = 0;
    uint32_t height = 0;
    TextureUse use = TextureUse::kColor;
    PixelFormat format = PixelFormat::kRgba8;
    std::vector<std::vector<uint8_t>> levels;
    // What a compressed image of normals has instead of alpha, as BC4.
    std::vector<std::vector<uint8_t>> agreement;
};

// How many versions an image of this size has.
uint32_t level_count(uint32_t width, uint32_t height);
// How many bytes an image takes, without its smaller versions.
size_t level_size(PixelFormat format, uint32_t width, uint32_t height);

// File name endings that load_texture reads.
const std::vector<std::string>& texture_suffixes();

// Makes the smaller versions, without compression.
std::shared_ptr<const Texture> make_texture(uint32_t width, uint32_t height,
                                            std::vector<uint8_t> pixels, TextureUse use);
// Decodes the contents of an image file, and compresses it if that suits its use. The name is only
// used in errors.
Result<std::shared_ptr<const Texture>> decode_texture(std::string_view file, TextureUse use,
                                                      const std::string& name);
Result<std::shared_ptr<const Texture>> load_texture(const std::filesystem::path& path,
                                                    TextureUse use);
// Whether an image file can be read.
std::optional<Error> check_image(const std::filesystem::path& path);

}  // namespace kiln
