#pragma once

#include <filesystem>
#include <optional>
#include <vector>

#include "kiln/render/gpu_device.h"

namespace kiln {

// Channel values as floats, interleaved. sRGB formats are not converted to linear.
struct FloatImage {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t channels = 0;
    std::vector<float> values;

    float at(uint32_t x, uint32_t y, uint32_t channel) const {
        return values[(size_t{y} * width + x) * channels + channel];
    }
};

Result<FloatImage> to_float(const Image& image);

// Cuts out a rectangle. Leaves out what is beyond the edges, and fails if nothing is left.
Result<Image> crop(const Image& image, uint32_t x, uint32_t y, uint32_t width, uint32_t height);

// Writes .png for 8-bit images, and .exr for any image. The extension picks the format.
std::optional<Error> write_image(const std::filesystem::path& path, const Image& image);

}  // namespace kiln
