#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

#include "kiln/scene/components.h"

namespace kiln {

// Waves come in four sizes. Those of one size repeat after a tile, which the GPU draws into images.
// The tiles of different sizes are turned against each other, so that nobody sees them repeat.
constexpr uint32_t kWaveSizes = 4;
// Waves repeat up to this often along each side of their tile, in both directions. Every number of
// times along X and along Z is a cell, with one wave.
constexpr int kMostRepeats = 40;
constexpr uint32_t kCellsInRow = 2 * kMostRepeats + 1;
constexpr uint32_t kWaveCells = kCellsInRow * kCellsInRow;
// All waves are where they were after this many seconds. Without that, numbers would become too
// large to know small waves exactly.
constexpr double kWavePeriod = 512.0;

struct Wave {
    uint32_t size = 0;
    glm::ivec2 count{0};        // how often it repeats along each side of the tile
    glm::vec2 direction{0.0f};  // in which it moves, along X and Z
    float height = 0.0f;        // of its crest over calm water, in meters
    float per_meter = 0.0f;     // radians
    uint32_t turns = 0;         // how often it repeats in kWavePeriod
    float start = 0.0f;         // radians
};

// Must match waves_fourier.glsl.
struct WaveCell {
    glm::vec2 height{0.0f};  // times cosine and sine of the start
    uint32_t turns = 0;
};

struct WaveSet {
    std::array<float, kWaveSizes> tiles{};  // width in meters
    // Those that matter to a boat. There are thousands of others, but together they move the
    // surface by only a few percent of its usual height.
    std::vector<Wave> large;
    // All of them: kWaveCells for each size, by their number of repeats along Z and then X.
    std::vector<WaveCell> cells;
    float choppiness = 0.0f;      // how far points move sideways, as a share of up and down
    float typical_height = 0.0f;  // square root of the average square, in meters
};

// The waves that wind makes, from measurements of the North Sea (JONSWAP). The same water always
// has the same waves.
WaveSet make_waves(const Water& water);

// The place of a wave in the cells of its size.
constexpr uint32_t wave_cell(glm::ivec2 count) {
    return static_cast<uint32_t>((count.y + kMostRepeats) * static_cast<int>(kCellsInRow) +
                                 count.x + kMostRepeats);
}
// How the tile of a size is turned: cosine and sine.
glm::vec2 wave_turn(uint32_t size);
// How much waves do near the edge of the water, where nothing may move sideways. 0 to 1.
float wave_freedom(const Water& water, const WaveSet& set, glm::vec2 place);

struct WaterPoint {
    float height = 0.0f;
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
};
// The surface above or below a place, both relative to the middle of the water. The waves on the
// screen are the same, except for the small ones.
WaterPoint waves_at(const Water& water, const WaveSet& set, glm::vec2 place, double time);

// Where the water of an entity is. Water stays level, so only its place and direction count.
glm::mat4 water_place(const glm::mat4& world);

}  // namespace kiln
