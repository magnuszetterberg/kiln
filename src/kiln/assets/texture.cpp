#include "kiln/assets/texture.h"

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>

#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr int kMaxSize = 8192;

// Conversions between sRGB bytes and linear light, as tables because every pixel needs them.
struct SrgbTables {
    static constexpr int kSteps = 65536;
    std::array<float, 256> to_linear;
    std::vector<uint8_t> from_linear;

    SrgbTables() : from_linear(kSteps) {
        for (int i = 0; i < 256; ++i) {
            const float value = static_cast<float>(i) / 255.0f;
            to_linear[static_cast<size_t>(i)] =
                value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
        }
        for (int i = 0; i < kSteps; ++i) {
            const float value = static_cast<float>(i) / static_cast<float>(kSteps - 1);
            const float encoded = value <= 0.0031308f
                                      ? value * 12.92f
                                      : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
            from_linear[static_cast<size_t>(i)] = static_cast<uint8_t>(encoded * 255.0f + 0.5f);
        }
    }
};

const SrgbTables& srgb() {
    static const SrgbTables tables;
    return tables;
}

uint8_t to_byte(float value) {
    return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

glm::vec4 read_pixel(const uint8_t* pixel, TextureUse use) {
    const glm::vec4 value = glm::vec4(pixel[0], pixel[1], pixel[2], pixel[3]) / 255.0f;
    if (use == TextureUse::kColor) {
        const auto& table = srgb().to_linear;
        return {table[pixel[0]], table[pixel[1]], table[pixel[2]], value.a};
    }
    if (use == TextureUse::kNormal) {
        const glm::vec3 direction = glm::vec3(value) * 2.0f - 1.0f;
        const float length = glm::length(direction);
        return glm::vec4(length > 0.0f ? direction / length * value.a : glm::vec3(0.0f), 0.0f);
    }
    return value;
}

void write_pixel(uint8_t* pixel, glm::vec4 value, TextureUse use) {
    if (use == TextureUse::kNormal) {
        const float length = glm::length(glm::vec3(value));
        const glm::vec3 direction =
            length > 0.0f ? glm::vec3(value) / length : glm::vec3(0.0f, 0.0f, 1.0f);
        value = glm::vec4(direction * 0.5f + 0.5f, length);
    }
    for (int i = 0; i < 4; ++i) {
        if (use == TextureUse::kColor && i < 3) {
            const float step = std::clamp(value[i], 0.0f, 1.0f) * (SrgbTables::kSteps - 1);
            pixel[i] = srgb().from_linear[static_cast<size_t>(step + 0.5f)];
        } else {
            pixel[i] = to_byte(value[i]);
        }
    }
}

}  // namespace

const std::vector<std::string>& texture_suffixes() {
    static const std::vector<std::string> suffixes = {".png", ".jpg", ".jpeg", ".tga", ".bmp"};
    return suffixes;
}

std::shared_ptr<const Texture> make_texture(uint32_t width, uint32_t height,
                                            std::vector<uint8_t> pixels, TextureUse use) {
    auto texture = std::make_shared<Texture>();
    texture->width = width;
    texture->height = height;
    texture->use = use;
    if (use == TextureUse::kNormal) {
        // A single pixel is one direction, whatever the file has as alpha.
        for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
    }
    texture->levels.push_back(std::move(pixels));
    while (width > 1 || height > 1) {
        const uint32_t new_width = std::max(width / 2, 1u);
        const uint32_t new_height = std::max(height / 2, 1u);
        const std::vector<uint8_t>& from = texture->levels.back();
        std::vector<uint8_t> level(size_t{new_width} * new_height * 4);
        for (uint32_t y = 0; y < new_height; ++y) {
            // Uneven sizes average three rows or columns, so that no pixel is left out.
            const uint32_t y0 = y * height / new_height;
            const uint32_t y1 = (y + 1) * height / new_height;
            for (uint32_t x = 0; x < new_width; ++x) {
                const uint32_t x0 = x * width / new_width;
                const uint32_t x1 = (x + 1) * width / new_width;
                glm::vec4 sum(0.0f);
                for (uint32_t row = y0; row < y1; ++row) {
                    for (uint32_t column = x0; column < x1; ++column) {
                        sum += read_pixel(&from[(size_t{row} * width + column) * 4], use);
                    }
                }
                write_pixel(&level[(size_t{y} * new_width + x) * 4],
                            sum / static_cast<float>((x1 - x0) * (y1 - y0)), use);
            }
        }
        texture->levels.push_back(std::move(level));
        width = new_width;
        height = new_height;
    }
    return texture;
}

Result<std::shared_ptr<const Texture>> decode_texture(std::string_view file, TextureUse use,
                                                      const std::string& name) {
    const auto* bytes = reinterpret_cast<const stbi_uc*>(file.data());
    int width = 0;
    int height = 0;
    int channels = 0;
    const int size = static_cast<int>(std::min(file.size(), size_t{INT32_MAX}));
    // The size is checked first, so that a damaged file cannot ask for lots of memory.
    if (stbi_info_from_memory(bytes, size, &width, &height, &channels) == 0) {
        return Error{"cannot read this image", "use a .png, .jpg, .tga, or .bmp file", name};
    }
    if (width > kMaxSize || height > kMaxSize) {
        return Error{
            "this image is " + std::to_string(width) + "x" + std::to_string(height) + " pixels",
            "the largest size is " + std::to_string(kMaxSize), name};
    }
    stbi_uc* decoded = stbi_load_from_memory(bytes, size, &width, &height, &channels, 4);
    if (decoded == nullptr) {
        return Error{"this image is damaged: " + std::string(stbi_failure_reason()),
                     "save it again", name};
    }
    std::vector<uint8_t> pixels(
        decoded, decoded + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    stbi_image_free(decoded);
    return make_texture(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                        std::move(pixels), use);
}

Result<std::shared_ptr<const Texture>> load_texture(const std::filesystem::path& path,
                                                    TextureUse use) {
    const Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    return decode_texture(file.value(), use, path.generic_string());
}

}  // namespace kiln
