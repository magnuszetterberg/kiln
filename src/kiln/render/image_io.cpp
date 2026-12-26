#include "kiln/render/image_io.h"

#include <stb_image_write.h>

#include <bit>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <string>
#include <string_view>

#include "kiln/core/text.h"

namespace kiln {
namespace {

static_assert(std::endian::native == std::endian::little, "EXR files are little-endian");

bool is_8_bit(nvrhi::Format format) {
    return format == nvrhi::Format::RGBA8_UNORM || format == nvrhi::Format::SRGBA8_UNORM;
}

template <typename Stored, typename Convert>
void convert_all(const Image& image, FloatImage& out, Convert convert) {
    out.values.resize(image.pixels.size() / sizeof(Stored));
    for (size_t i = 0; i < out.values.size(); ++i) {
        Stored stored{};
        std::memcpy(&stored, &image.pixels[i * sizeof(Stored)], sizeof(Stored));
        out.values[i] = convert(stored);
    }
}

template <typename T>
void append(std::string& out, const T& value) {
    char bytes[sizeof(T)];
    std::memcpy(bytes, &value, sizeof(T));
    out.append(bytes, sizeof(T));
}

void append_attribute(std::string& out, std::string_view name, std::string_view type,
                      const std::string& data) {
    out.append(name).push_back('\0');
    out.append(type).push_back('\0');
    append(out, static_cast<int32_t>(data.size()));
    out += data;
}

// An uncompressed scanline OpenEXR file with 32-bit float channels.
std::string encode_exr(const FloatImage& image) {
    // EXR stores channels in alphabetical order.
    const std::string_view names = image.channels == 1 ? "Y" : "ABGR";
    const auto source_channel = [&](size_t i) { return image.channels == 1 ? 0 : 3 - i; };
    const int32_t width = static_cast<int32_t>(image.width);
    const int32_t height = static_cast<int32_t>(image.height);

    std::string out;
    append(out, uint32_t{20000630});
    append(out, uint32_t{2});
    std::string channels;
    for (const char name : names) {
        channels += name;
        channels += '\0';
        append(channels, int32_t{2});  // 32-bit float
        append(channels, int32_t{0});
        append(channels, int32_t{1});
        append(channels, int32_t{1});
    }
    channels += '\0';
    append_attribute(out, "channels", "chlist", channels);
    append_attribute(out, "compression", "compression", std::string(1, '\0'));
    std::string window;
    for (const int32_t value : {0, 0, width - 1, height - 1}) append(window, value);
    append_attribute(out, "dataWindow", "box2i", window);
    append_attribute(out, "displayWindow", "box2i", window);
    append_attribute(out, "lineOrder", "lineOrder", std::string(1, '\0'));
    std::string one;
    append(one, 1.0f);
    append_attribute(out, "pixelAspectRatio", "float", one);
    append_attribute(out, "screenWindowCenter", "v2f", std::string(8, '\0'));
    append_attribute(out, "screenWindowWidth", "float", one);
    out += '\0';

    const size_t row_size = names.size() * image.width * sizeof(float);
    const uint64_t first_row = out.size() + size_t{image.height} * sizeof(uint64_t);
    for (uint64_t row = 0; row < image.height; ++row) {
        append(out, first_row + row * (row_size + 8));
    }
    for (uint32_t row = 0; row < image.height; ++row) {
        append(out, static_cast<int32_t>(row));
        append(out, static_cast<int32_t>(row_size));
        for (size_t i = 0; i < names.size(); ++i) {
            for (uint32_t x = 0; x < image.width; ++x) {
                append(out, image.at(x, row, static_cast<uint32_t>(source_channel(i))));
            }
        }
    }
    return out;
}

void append_png(void* out, void* data, int size) {
    static_cast<std::string*>(out)->append(static_cast<const char*>(data),
                                           static_cast<size_t>(size));
}

}  // namespace

Result<Image> crop(const Image& image, uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    if (x >= image.width || y >= image.height || width == 0 || height == 0) {
        return Error{
            "there is nothing to cut out at " + std::to_string(x) + "," + std::to_string(y),
            "the picture is " + std::to_string(image.width) + "x" + std::to_string(image.height) +
                " pixels"};
    }
    Image out{
        std::min(width, image.width - x), std::min(height, image.height - y), image.format, {}};
    const size_t pixel = image.pixels.size() / (size_t{image.width} * image.height);
    out.pixels.reserve(pixel * out.width * out.height);
    for (size_t row = y; row < size_t{y} + out.height; ++row) {
        const std::byte* first = &image.pixels[(row * image.width + x) * pixel];
        out.pixels.insert(out.pixels.end(), first, first + out.width * pixel);
    }
    return out;
}

Result<FloatImage> to_float(const Image& image) {
    FloatImage out{image.width, image.height, 4, {}};
    if (is_8_bit(image.format)) {
        convert_all<uint8_t>(image, out, [](uint8_t v) { return static_cast<float>(v) / 255.0f; });
    } else if (image.format == nvrhi::Format::RGBA16_FLOAT) {
        convert_all<uint16_t>(image, out, [](uint16_t v) { return glm::unpackHalf1x16(v); });
    } else if (image.format == nvrhi::Format::RGBA16_SNORM) {
        convert_all<uint16_t>(image, out, [](uint16_t v) { return glm::unpackSnorm1x16(v); });
    } else if (image.format == nvrhi::Format::R32_FLOAT) {
        out.channels = 1;
        convert_all<float>(image, out, [](float v) { return v; });
    } else if (image.format == nvrhi::Format::RG16_FLOAT) {
        FloatImage pairs{image.width, image.height, 2, {}};
        convert_all<uint16_t>(image, pairs, [](uint16_t v) { return glm::unpackHalf1x16(v); });
        for (size_t i = 0; i + 1 < pairs.values.size(); i += 2) {
            out.values.insert(out.values.end(), {pairs.values[i], pairs.values[i + 1], 0.0f, 1.0f});
        }
    } else {
        return Error{
            std::string("cannot convert image format ") + nvrhi::getFormatInfo(image.format).name,
            "capture another render target"};
    }
    return out;
}

std::optional<Error> write_image(const std::filesystem::path& path, const Image& image) {
    const std::string extension = path.extension().string();
    if (extension == ".exr") {
        const Result<FloatImage> converted = to_float(image);
        if (!converted.ok()) return converted.error();
        return write_file(path, encode_exr(converted.value()));
    }
    if (extension != ".png") {
        return Error{"cannot write images as \"" + extension + "\"", "use .png or .exr",
                     path.generic_string()};
    }
    if (!is_8_bit(image.format)) {
        return Error{"this render target does not fit in a PNG", "use .exr, which keeps all values",
                     path.generic_string()};
    }
    std::string png;
    const int width = static_cast<int>(image.width);
    if (stbi_write_png_to_func(append_png, &png, width, static_cast<int>(image.height), 4,
                               image.pixels.data(), width * 4) == 0) {
        return Error{"cannot encode the PNG", "try .exr", path.generic_string()};
    }
    return write_file(path, png);
}

}  // namespace kiln
