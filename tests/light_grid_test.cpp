#include "kiln/render/light_grid.h"

#include <doctest/doctest.h>

#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <random>

namespace {

constexpr glm::uvec2 kSize(500, 300);  // not a multiple of the tile size
constexpr glm::vec2 kScale(1.2f, 2.0f);

bool contains(const kiln::LightGrid& grid, uint32_t tile, uint32_t shell, size_t light) {
    const size_t first_shell = size_t{grid.tiles.x} * grid.tiles.y;
    const uint32_t sets = grid.bits[tile * grid.words + light / 32] &
                          grid.bits[(first_shell + shell) * grid.words + light / 32];
    return (sets >> (light % 32) & 1) != 0;
}

}  // namespace

TEST_CASE("every surface finds all lights that reach it, and few others") {
    std::mt19937 random(5);
    const auto pick = [&](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    std::vector<kiln::RenderScene::LightSource> lights(200);
    for (auto& source : lights) {
        source.light.type = pick(0, 1) < 0.5f ? kiln::LightType::kPoint : kiln::LightType::kSpot;
        source.light.range = pick(0.5f, 6.0f);
        source.light.outer_angle = pick(5.0f, 80.0f);
        // Also around and behind the camera.
        source.position = {pick(-20, 20), pick(-10, 10), pick(-40, 10)};
        source.direction = glm::normalize(glm::vec3(pick(-1, 1), pick(-1, 1), pick(-1, 1)));
    }
    lights[70] = {};
    lights[70].light.type = kiln::LightType::kDirectional;
    const glm::mat4 camera = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(1, 2, 3)), 0.3f,
                                         glm::vec3(0.2f, 1.0f, 0.1f));
    const kiln::LightGrid grid = kiln::build_light_grid(lights, camera, kScale, kSize);
    CHECK(grid.words == 7);

    size_t missing = 0;
    size_t found = 0;
    size_t useful = 0;
    for (int i = 0; i < 5000; ++i) {
        const glm::vec2 pixel(pick(0, 500), pick(0, 300));
        const glm::vec2 place(pixel.x / 250.0f - 1.0f, 1.0f - pixel.y / 150.0f);
        const glm::vec3 point = glm::vec3(place / kScale, -1.0f) * std::exp(pick(-2.0f, 3.7f));
        const glm::vec3 position(camera * glm::vec4(point, 1.0f));
        const uint32_t tile = static_cast<uint32_t>(pixel.y) / kiln::kLightTileSize * grid.tiles.x +
                              static_cast<uint32_t>(pixel.x) / kiln::kLightTileSize;
        const uint32_t shell = kiln::light_shell(glm::length(point));
        for (size_t k = 0; k < lights.size(); ++k) {
            const kiln::Light& light = lights[k].light;
            const glm::vec3 offset = position - lights[k].position;
            bool reaches =
                light.type == kiln::LightType::kDirectional || glm::length(offset) <= light.range;
            if (light.type == kiln::LightType::kSpot) {
                reaches = reaches && glm::dot(glm::normalize(offset), lights[k].direction) >=
                                         std::cos(glm::radians(light.outer_angle));
            }
            const bool listed = contains(grid, tile, shell, k);
            missing += reaches && !listed ? 1 : 0;
            found += listed ? 1 : 0;
            useful += reaches ? 1 : 0;
        }
    }
    CHECK(missing == 0);
    CHECK(useful > 5000);
    // Without the grid, this would be 1,000,000.
    CHECK(found < 60000);
}

TEST_CASE("a grid without lights still has room for its sets") {
    const kiln::LightGrid grid = kiln::build_light_grid({}, glm::mat4(1.0f), kScale, {64, 33});
    CHECK(grid.tiles == glm::uvec2(2, 2));
    CHECK(grid.bits.size() == 4 + kiln::kLightShells);
}
