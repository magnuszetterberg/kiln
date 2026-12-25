#pragma once

#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

// A panorama of the light around the scene. The middle of the image is -Z, and right is +X.
struct Sky {
    // A light so small and bright that it must cast sharp shadows, which an image cannot do.
    struct Sun {
        glm::vec3 direction{0.0f, 1.0f, 0.0f};  // toward the sun
        glm::vec3 color{0.0f};                  // light on a surface that faces it
        float angle = 0.5f;                     // width in degrees
    };

    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<glm::vec3> pixels;
    std::optional<Sun> sun;
};

const std::vector<std::string>& sky_suffixes();
bool is_sky_file(const std::string& path);

// Loads an .hdr panorama that is twice as wide as high. With separate_sun, takes the sun out of the
// image if there is one.
Result<std::shared_ptr<const Sky>> load_sky(const std::filesystem::path& path, bool separate_sun);

// The direction that a point of the panorama shows. Both go from 0 to 1, starting at the top left.
glm::vec3 sky_direction(float u, float v);

}  // namespace kiln
