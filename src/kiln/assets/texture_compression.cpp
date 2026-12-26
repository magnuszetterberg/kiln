#include "kiln/assets/texture_compression.h"

#include <bc7enc.h>
#include <stb_dxt.h>

#include <algorithm>
#include <array>

#include "kiln/core/parallel.h"

namespace kiln {
namespace {

constexpr uint32_t kBlock = 4;
constexpr uint32_t kFewestPixels = 128 * 128;

// 4 by 4 pixels with 4 bytes each.
using Pixels = std::array<uint8_t, kBlock * kBlock * 4>;

// Pixels past the edge repeat the last ones.
Pixels read_block(const std::vector<uint8_t>& level, uint32_t width, uint32_t height, uint32_t left,
                  uint32_t top) {
    Pixels pixels;
    for (uint32_t i = 0; i < kBlock * kBlock; ++i) {
        const uint32_t x = std::min(left + i % kBlock, width - 1);
        const uint32_t y = std::min(top + i / kBlock, height - 1);
        std::copy_n(&level[(size_t{y} * width + x) * 4], 4, &pixels[size_t{i} * 4]);
    }
    return pixels;
}

// Calls encode(to, pixels) for every block.
template <typename Encode>
std::vector<uint8_t> encode_level(const std::vector<uint8_t>& level, uint32_t width,
                                  uint32_t height, PixelFormat format, Encode encode) {
    std::vector<uint8_t> blocks(level_size(format, width, height));
    const size_t row_size = level_size(format, width, 1);
    constexpr uint32_t kRowsAtOnce = 8;
    const uint32_t rows = (height + kBlock - 1) / kBlock;
    const uint32_t columns = (width + kBlock - 1) / kBlock;
    parallel_for((rows + kRowsAtOnce - 1) / kRowsAtOnce, [&](size_t part) {
        const uint32_t first = static_cast<uint32_t>(part) * kRowsAtOnce;
        for (uint32_t row = first; row < std::min(first + kRowsAtOnce, rows); ++row) {
            for (uint32_t column = 0; column < columns; ++column) {
                encode(&blocks[row * row_size + column * (row_size / columns)],
                       read_block(level, width, height, column * kBlock, row * kBlock));
            }
        }
    });
    return blocks;
}

bc7enc_compress_block_params color_quality() {
    // Its tables are made once.
    static const bool ready = (bc7enc_compress_block_init(), true);
    static_cast<void>(ready);
    bc7enc_compress_block_params quality;
    bc7enc_compress_block_params_init(&quality);
    // The images are lit and can be tinted, so an error in blue counts as much as one in green.
    bc7enc_compress_block_params_init_linear_weights(&quality);
    // More take several times as long, and make images better by less than half a decibel.
    quality.m_max_partitions_mode = 4;
    return quality;
}

}  // namespace

bool should_compress(uint32_t width, uint32_t height, TextureUse use) {
    return use != TextureUse::kPicture && use != TextureUse::kWeights &&
           uint64_t{width} * height >= kFewestPixels;
}

Texture compress(const Texture& texture) {
    Texture compressed;
    compressed.width = texture.width;
    compressed.height = texture.height;
    compressed.use = texture.use;
    // Two channels of their own keep directions and roughness more exact than BC7 can.
    compressed.format = is_color(texture.use) ? PixelFormat::kBc7 : PixelFormat::kBc5;
    const bc7enc_compress_block_params quality = color_quality();
    for (uint32_t i = 0; i < texture.levels.size(); ++i) {
        const std::vector<uint8_t>& level = texture.levels[i];
        const uint32_t width = std::max(texture.width >> i, 1u);
        const uint32_t height = std::max(texture.height >> i, 1u);
        if (compressed.format == PixelFormat::kBc7) {
            const auto encode = [&](uint8_t* to, const Pixels& pixels) {
                bc7enc_compress_block(to, pixels.data(), &quality);
            };
            compressed.levels.push_back(
                encode_level(level, width, height, compressed.format, encode));
            continue;
        }
        const auto encode = [](uint8_t* to, const Pixels& pixels) {
            std::array<uint8_t, kBlock * kBlock * 2> pairs;
            for (size_t k = 0; k < pairs.size(); ++k) pairs[k] = pixels[k / 2 * 4 + k % 2];
            stb_compress_bc5_block(to, pairs.data());
        };
        compressed.levels.push_back(encode_level(level, width, height, compressed.format, encode));
        if (texture.use != TextureUse::kNormal) continue;
        const auto encode_alpha = [](uint8_t* to, const Pixels& pixels) {
            std::array<uint8_t, kBlock * kBlock> alpha;
            for (size_t k = 0; k < alpha.size(); ++k) alpha[k] = pixels[k * 4 + 3];
            stb_compress_bc4_block(to, alpha.data());
        };
        compressed.agreement.push_back(
            encode_level(level, width, height, PixelFormat::kBc4, encode_alpha));
    }
    return compressed;
}

}  // namespace kiln
