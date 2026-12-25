#include "kiln/assets/sky.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <utility>

#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr int kMaxFileWidth = 16384;
constexpr uint32_t kMaxWidth = 4096;
// The largest number that the 16-bit textures on the GPU can hold is 65504.
constexpr float kMaxValue = 65000.0f;

float luminance(glm::vec3 color) {
    return glm::dot(color, glm::vec3(0.2126f, 0.7152f, 0.0722f));
}

void halve(Sky& sky) {
    const uint32_t width = sky.width / 2;
    const uint32_t height = sky.height / 2;
    std::vector<glm::vec3> pixels(size_t{width} * height);
    for (uint32_t y = 0; y < height; ++y) {
        const glm::vec3* top = &sky.pixels[size_t{y} * 2 * sky.width];
        const glm::vec3* bottom = top + sky.width;
        for (uint32_t x = 0; x < width; ++x) {
            pixels[size_t{y} * width + x] =
                (top[x * 2] + top[x * 2 + 1] + bottom[x * 2] + bottom[x * 2 + 1]) * 0.25f;
        }
    }
    sky = {width, height, std::move(pixels), {}};
}

// Calls visit(pixel, direction, solid angle) for every pixel.
template <typename Visit>
void each_pixel(Sky& sky, Visit visit) {
    const float width = static_cast<float>(sky.width);
    const float height = static_cast<float>(sky.height);
    for (uint32_t y = 0; y < sky.height; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / height;
        const float angle = glm::two_pi<float>() / width * glm::pi<float>() / height *
                            std::sin(v * glm::pi<float>());
        for (uint32_t x = 0; x < sky.width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / width;
            visit(sky.pixels[size_t{y} * sky.width + x], sky_direction(u, v), angle);
        }
    }
}

void separate(Sky& sky) {
    // Larger things, such as windows and studio lights, are left in the image.
    const float inner = std::cos(glm::radians(5.0f));
    const float outer = std::cos(glm::radians(8.0f));
    glm::vec3 center(0.0f);
    float brightest = 0.0f;
    float average = 0.0f;
    each_pixel(sky, [&](const glm::vec3& pixel, glm::vec3 direction, float angle) {
        const float value = luminance(pixel);
        average += value * angle / (4.0f * glm::pi<float>());
        if (value > brightest) {
            brightest = value;
            center = direction;
        }
    });

    float around = 0.0f;
    float around_angle = 0.0f;
    float around_brightest = 0.0f;
    each_pixel(sky, [&](const glm::vec3& pixel, glm::vec3 direction, float angle) {
        const float cosine = glm::dot(direction, center);
        if (cosine > inner || cosine < outer) return;
        around += luminance(pixel) * angle;
        around_angle += angle;
        around_brightest = std::max(around_brightest, luminance(pixel));
    });
    if (around_angle == 0.0f) return;
    // Keeps the glow around the sun, up to this brightness.
    const float limit = 8.0f * std::max(around / around_angle, average * 0.1f);
    if (brightest <= limit || around_brightest > limit) return;

    glm::vec3 color(0.0f);
    glm::vec3 direction_sum(0.0f);
    each_pixel(sky, [&](const glm::vec3& pixel, glm::vec3 direction, float angle) {
        const float value = luminance(pixel);
        if (value <= limit || glm::dot(direction, center) < inner) return;
        const glm::vec3 excess = pixel * (1.0f - limit / value) * angle;
        color += excess;
        direction_sum += direction * luminance(excess);
    });
    // A sun that adds little to the light of the whole sky would only cost performance.
    if (luminance(color) < 0.1f * average * glm::pi<float>()) return;

    Sky::Sun sun;
    sun.direction = glm::normalize(direction_sum);
    sun.color = color;
    const float solid_angle = luminance(color) / brightest;
    const float half_angle = std::acos(std::max(1.0f - solid_angle / glm::two_pi<float>(), -1.0f));
    sun.angle = std::clamp(glm::degrees(half_angle) * 2.0f, 0.5f, 10.0f);
    each_pixel(sky, [&](glm::vec3& pixel, glm::vec3 direction, float) {
        const float value = luminance(pixel);
        if (value > limit && glm::dot(direction, center) >= inner) pixel *= limit / value;
    });
    sky.sun = sun;
}

}  // namespace

const std::vector<std::string>& sky_suffixes() {
    static const std::vector<std::string> suffixes = {".hdr"};
    return suffixes;
}

bool is_sky_file(const std::string& path) {
    return path.ends_with(".hdr");
}

glm::vec3 sky_direction(float u, float v) {
    const float around = (u - 0.5f) * glm::two_pi<float>();
    const float down = v * glm::pi<float>();
    return {std::sin(down) * std::sin(around), std::cos(down), -std::sin(down) * std::cos(around)};
}

Result<std::shared_ptr<const Sky>> load_sky(const std::filesystem::path& path, bool separate_sun) {
    const Result<std::string> file = read_file(path);
    if (!file.ok()) return file.error();
    const std::string name = path.generic_string();
    const auto* bytes = reinterpret_cast<const stbi_uc*>(file.value().data());
    const int size = static_cast<int>(std::min(file.value().size(), size_t{INT32_MAX}));
    int width = 0;
    int height = 0;
    int channels = 0;
    if (stbi_is_hdr_from_memory(bytes, size) == 0 ||
        stbi_info_from_memory(bytes, size, &width, &height, &channels) == 0) {
        return Error{"cannot read this panorama", "download the .hdr version, not .exr", name};
    }
    if (width != height * 2 || width > kMaxFileWidth || width < 8) {
        return Error{"this image is " + std::to_string(width) + "x" + std::to_string(height) +
                         " pixels, which is not a panorama Kiln can use",
                     "it must be twice as wide as high, and at most " +
                         std::to_string(kMaxFileWidth) + " wide",
                     name};
    }
    float* decoded = stbi_loadf_from_memory(bytes, size, &width, &height, &channels, 3);
    if (decoded == nullptr) {
        return Error{"this panorama is damaged: " + std::string(stbi_failure_reason()),
                     "download it again", name};
    }
    auto sky = std::make_shared<Sky>();
    sky->width = static_cast<uint32_t>(width);
    sky->height = static_cast<uint32_t>(height);
    sky->pixels.resize(size_t{sky->width} * sky->height);
    for (size_t i = 0; i < sky->pixels.size(); ++i) {
        for (int c = 0; c < 3; ++c) {
            const float value = decoded[i * 3 + static_cast<size_t>(c)];
            sky->pixels[i][c] = value > 0.0f ? value : 0.0f;
        }
    }
    stbi_image_free(decoded);
    while (sky->width > kMaxWidth && sky->height % 2 == 0) halve(*sky);
    if (separate_sun) separate(*sky);
    for (glm::vec3& pixel : sky->pixels) pixel = glm::min(pixel, glm::vec3(kMaxValue));
    return std::shared_ptr<const Sky>(std::move(sky));
}

}  // namespace kiln
