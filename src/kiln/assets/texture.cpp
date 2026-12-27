#include "kiln/assets/texture.h"

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <glm/glm.hpp>

#include "kiln/assets/texture_cache.h"
#include "kiln/assets/texture_compression.h"
#include "kiln/core/parallel.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr int kMaxSize = 16384;  // what every GPU of a desktop computer can do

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
    if (is_color(use)) {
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
        if (is_color(use) && i < 3) {
            const float step = std::clamp(value[i], 0.0f, 1.0f) * (SrgbTables::kSteps - 1);
            pixel[i] = srgb().from_linear[static_cast<size_t>(step + 0.5f)];
        } else {
            pixel[i] = to_byte(value[i]);
        }
    }
}

// The average of a block of pixels.
glm::vec4 average_pixels(const std::vector<uint8_t>& pixels, uint32_t width, glm::uvec2 low,
                         glm::uvec2 high, TextureUse use) {
    glm::vec4 sum(0.0f);
    glm::vec3 visible(0.0f);
    for (uint32_t y = low.y; y < high.y; ++y) {
        for (uint32_t x = low.x; x < high.x; ++x) {
            const glm::vec4 pixel = read_pixel(&pixels[(size_t{y} * width + x) * 4], use);
            sum += pixel;
            visible += glm::vec3(pixel) * pixel.a;
        }
    }
    // Invisible pixels often have a meaningless color, which must not show at the edges.
    const bool has_opacity = is_color(use) && use != TextureUse::kColor;
    const glm::uvec2 size = high - low;
    const glm::vec4 average = sum / static_cast<float>(size.x * size.y);
    return has_opacity && sum.a > 0.0f ? glm::vec4(visible / sum.a, average.a) : average;
}

// The opacity that a given share of the pixels exceeds.
float opacity_quantile(const std::vector<uint8_t>& pixels, float share) {
    std::array<size_t, 256> counts{};
    for (size_t i = 3; i < pixels.size(); i += 4) ++counts[pixels[i]];
    const float needed = share * static_cast<float>(pixels.size() / 4);
    size_t above = 0;
    for (size_t value = 255; value > 0; --value) {
        above += counts[value];
        if (static_cast<float>(above) >= needed) return static_cast<float>(value) / 255.0f;
    }
    return 0.0f;
}

// Averaging makes thin leaves and wires vanish from afar. Raises the opacity of smaller versions,
// so that as much stays visible as in the full image (Castano 2010).
void keep_coverage(Texture& texture) {
    size_t visible = 0;
    const std::vector<uint8_t>& full = texture.levels.front();
    for (size_t i = 3; i < full.size(); i += 4) visible += full[i] >= 128 ? 1 : 0;
    const float share = static_cast<float>(visible) / static_cast<float>(full.size() / 4);
    if (visible == 0) return;
    for (size_t level = 1; level < texture.levels.size(); ++level) {
        std::vector<uint8_t>& pixels = texture.levels[level];
        const float edge = opacity_quantile(pixels, share);
        if (edge == 0.0f) continue;
        for (size_t i = 3; i < pixels.size(); i += 4) {
            pixels[i] = to_byte(static_cast<float>(pixels[i]) / 255.0f * 0.502f / edge);
        }
    }
}

// What an image file holds, with 4 bytes per pixel.
struct Decoded {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> pixels;
};

int file_size(std::string_view file) {
    return static_cast<int>(std::min(file.size(), size_t{INT32_MAX}));
}

// The size is checked first, so that a damaged file cannot ask for lots of memory.
Result<glm::uvec2> decode_size(std::string_view file, const std::string& name) {
    int width = 0;
    int height = 0;
    int channels = 0;
    if (stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(file.data()), file_size(file),
                              &width, &height, &channels) == 0) {
        return Error{"cannot read this image", "use a .png, .jpg, .tga, or .bmp file", name};
    }
    if (width > kMaxSize || height > kMaxSize) {
        return Error{
            "this image is " + std::to_string(width) + "x" + std::to_string(height) + " pixels",
            "the largest size is " + std::to_string(kMaxSize), name};
    }
    return glm::uvec2(width, height);
}

Result<Decoded> decode(std::string_view file, const std::string& name) {
    const Result<glm::uvec2> size = decode_size(file, name);
    if (!size.ok()) return size.error();
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(file.data()),
                                             file_size(file), &width, &height, &channels, 4);
    if (decoded == nullptr) {
        return Error{"this image is damaged: " + std::string(stbi_failure_reason()),
                     "save it again", name};
    }
    std::vector<uint8_t> pixels(
        decoded, decoded + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    stbi_image_free(decoded);
    return Decoded{size.value().x, size.value().y, std::move(pixels)};
}

}  // namespace

const std::vector<std::string>& texture_suffixes() {
    static const std::vector<std::string> suffixes = {".png", ".jpg", ".jpeg", ".tga", ".bmp"};
    return suffixes;
}

uint32_t level_count(uint32_t width, uint32_t height) {
    return static_cast<uint32_t>(std::bit_width(std::max({width, height, 1u})));
}

size_t level_size(PixelFormat format, uint32_t width, uint32_t height) {
    if (format == PixelFormat::kRgba8) return size_t{width} * height * 4;
    const size_t blocks = size_t{(width + 3) / 4} * ((height + 3) / 4);
    return blocks * (format == PixelFormat::kBc4 ? 8 : 16);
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
    if (use == TextureUse::kSurface) {
        // Files have metallic in blue, but the format for these images only has red and green.
        for (size_t i = 0; i < pixels.size(); i += 4) pixels[i] = pixels[i + 2];
    }
    texture->levels.push_back(std::move(pixels));
    while (width > 1 || height > 1) {
        const uint32_t new_width = std::max(width / 2, 1u);
        const uint32_t new_height = std::max(height / 2, 1u);
        const std::vector<uint8_t>& from = texture->levels.back();
        std::vector<uint8_t> level(size_t{new_width} * new_height * 4);
        const auto make_row = [&](uint32_t y) {
            // Uneven sizes average three rows or columns, so that no pixel is left out.
            const uint32_t y0 = y * height / new_height;
            const uint32_t y1 = (y + 1) * height / new_height;
            for (uint32_t x = 0; x < new_width; ++x) {
                const uint32_t x0 = x * width / new_width;
                const uint32_t x1 = (x + 1) * width / new_width;
                write_pixel(&level[(size_t{y} * new_width + x) * 4],
                            average_pixels(from, width, {x0, y0}, {x1, y1}, use), use);
            }
        };
        constexpr uint32_t kRowsAtOnce = 32;
        parallel_for((new_height + kRowsAtOnce - 1) / kRowsAtOnce, [&](size_t part) {
            const uint32_t first = static_cast<uint32_t>(part) * kRowsAtOnce;
            for (uint32_t y = first; y < std::min(first + kRowsAtOnce, new_height); ++y) {
                make_row(y);
            }
        });
        texture->levels.push_back(std::move(level));
        width = new_width;
        height = new_height;
    }
    if (use == TextureUse::kCutout) keep_coverage(*texture);
    return texture;
}

Result<std::shared_ptr<const Texture>> decode_texture(std::string_view file, TextureUse use,
                                                      const std::string& name) {
    const Result<glm::uvec2> size = decode_size(file, name);
    if (!size.ok()) return size.error();
    const bool compresses = should_compress(size.value().x, size.value().y, use);
    const TextureCache& cache = TextureCache::of_user();
    const TextureCache::Key key = compresses ? TextureCache::key(file, use) : TextureCache::Key();
    if (compresses) {
        if (std::optional<Texture> known = cache.load(key)) {
            return std::make_shared<const Texture>(std::move(*known));
        }
    }
    Result<Decoded> decoded = decode(file, name);
    if (!decoded.ok()) return decoded.error();
    std::shared_ptr<const Texture> texture =
        make_texture(size.value().x, size.value().y, std::move(decoded.value().pixels), use);
    if (compresses) {
        texture = std::make_shared<const Texture>(compress(*texture));
        cache.store(key, *texture);
    }
    return texture;
}

Result<std::shared_ptr<const Texture>> load_texture(const std::filesystem::path& path,
                                                    TextureUse use) {
    const Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    return decode_texture(file.value(), use, path.generic_string());
}

std::optional<Error> check_image(const std::filesystem::path& path) {
    const Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    const Result<Decoded> decoded = decode(file.value(), path.generic_string());
    if (!decoded.ok()) return decoded.error();
    return std::nullopt;
}

}  // namespace kiln
