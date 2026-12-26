#include "kiln/assets/waves.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "kiln/core/hash.h"

namespace kiln {
namespace {

constexpr float kGravity = 9.81f;
constexpr uint32_t kDirections = 3;
// The longest wave of a size repeats this often in a tile, and the shortest one the other.
constexpr float kFewest = 4.0f;
constexpr float kMost = 40.0f;

float random(uint32_t wave, uint32_t which) {
    const uint64_t hash = mix_hash(mix_hash(0, wave), which);
    return static_cast<float>(hash >> 40) / static_cast<float>(1 << 24);
}

// Energy of waves with a frequency, for wind that blew over this much water (Hasselmann 1973).
struct Spectrum {
    float peak;   // radians per second
    float scale;  // called alpha in the literature
    float alike;  // how many of the waves have the frequency of the peak, called gamma

    Spectrum(float wind, float fetch)
        : peak(22.0f * std::cbrt(kGravity * kGravity / (wind * fetch))),
          scale(0.076f * std::pow(wind * wind / (fetch * kGravity), 0.22f)) {
        // The sea stops growing at some point (Pierson and Moskowitz 1964). Its waves are then not
        // as much alike.
        const float grown = 0.855f * kGravity / wind;
        alike = std::lerp(1.0f, 3.3f, std::clamp(peak / grown - 1.0f, 0.0f, 1.0f));
        peak = std::max(peak, grown);
        scale = std::max(scale, 0.0081f);
    }
    float at(float frequency) const {
        const float width = frequency <= peak ? 0.07f : 0.09f;
        const float off = (frequency - peak) / (width * peak);
        // Short waves are as steep on every sea. With this, slopes vary as much as in photos of the
        // glitter of the sun (Cox and Munk 1954).
        const float t = std::clamp((frequency / peak - 1.2f) / 1.8f, 0.0f, 1.0f);
        const float height = std::lerp(scale, 0.0081f, t * t * (3.0f - 2.0f * t));
        return height * kGravity * kGravity / std::pow(frequency, 5.0f) *
               std::exp(-1.25f * std::pow(peak / frequency, 4.0f)) *
               std::pow(alike, std::exp(-0.5f * off * off));
    }
};

}  // namespace

glm::vec2 wave_turn(uint32_t size) {
    const float angle = 0.65f * static_cast<float>(size);
    return {std::cos(angle), std::sin(angle)};
}

WaveSet make_waves(const Water& water) {
    WaveSet set;
    set.choppiness = water.choppiness;
    const float wind = std::max(water.wind, 0.1f);
    const float fetch =
        std::max(water.fetch > 0.0f ? water.fetch : std::max(water.width, water.length), 1.0f);
    const Spectrum spectrum(wind, fetch);
    const float longest = glm::two_pi<float>() * kGravity / (spectrum.peak * spectrum.peak);
    // Not too small, or the repetition would show on a pond.
    float tile = std::max(5.0f * longest, 8.0f);
    const float toward = glm::radians(water.direction);
    // Without wind, water is flat.
    const float strength = water.waves * std::min(water.wind / 0.5f, 1.0f);
    double energy = 0.0;
    for (uint32_t size = 0; size < kWaveSizes; ++size) {
        // Not a whole number, so that tiles of different sizes do not end in the same place.
        if (size > 0) tile /= 9.7f;
        set.tiles[size] = tile;
        // The largest size also has the few waves that are longer.
        const float fewest = size == 0 ? 2.0f : kFewest;
        const float steps = static_cast<float>(kWavesPerSize / kDirections);
        const float growth = std::pow(kMost / fewest, 1.0f / steps);
        const auto frequency_of = [&](float count) {
            return std::sqrt(kGravity * glm::two_pi<float>() * count / tile);
        };
        for (uint32_t i = 0; i < kWavesPerSize; ++i) {
            const uint32_t id = size * kWavesPerSize + i;
            const float low = fewest * std::pow(growth, static_cast<float>(i / kDirections));
            const float count = low * std::pow(growth, random(id, 0));
            // Evenly spread over what a spread of the cosine squared to both sides of the wind has.
            const float share = (static_cast<float>(i % kDirections) + random(id, 1)) /
                                static_cast<float>(kDirections);
            float side = 0.0f;
            for (int step = 0; step < 8; ++step) {
                side -= (side / glm::pi<float>() + std::sin(2.0f * side) / glm::two_pi<float>() +
                         0.5f - share) /
                        std::max(2.0f / glm::pi<float>() * std::cos(side) * std::cos(side), 0.1f);
                side = std::clamp(side, -1.5f, 1.5f);
            }
            // Water with direction 0 has waves that move along -Z.
            const glm::vec2 along(-std::sin(toward + side), -std::cos(toward + side));
            const glm::vec2 turn = wave_turn(size);
            const glm::vec2 on_tile(turn.x * along.x + turn.y * along.y,
                                    -turn.y * along.x + turn.x * along.y);
            Wave wave;
            wave.count = glm::ivec2(glm::round(on_tile * count));
            if (wave.count == glm::ivec2(0)) wave.count.x = 1;
            const glm::vec2 whole(wave.count);
            wave.direction = glm::normalize(glm::vec2(turn.x * whole.x - turn.y * whole.y,
                                                      turn.y * whole.x + turn.x * whole.y));
            wave.per_meter = glm::two_pi<float>() * glm::length(whole) / tile;
            wave.per_second = std::sqrt(kGravity * wave.per_meter);
            wave.start = glm::two_pi<float>() * random(id, 2);
            const float band = frequency_of(low * growth) - frequency_of(low);
            wave.height = strength * std::sqrt(2.0f * spectrum.at(frequency_of(count)) * band /
                                               static_cast<float>(kDirections));
            energy += 0.5 * static_cast<double>(wave.height) * static_cast<double>(wave.height);
            set.waves.push_back(wave);
        }
    }
    set.typical_height = static_cast<float>(std::sqrt(energy));
    return set;
}

float wave_freedom(const Water& water, const WaveSet& set, glm::vec2 place) {
    const glm::vec2 inside = 0.5f * glm::vec2(water.width, water.length) - glm::abs(place);
    const float room = 4.0f * set.typical_height + 0.01f;
    return std::clamp(std::min(inside.x, inside.y) / room, 0.0f, 1.0f);
}

WaterPoint waves_at(const Water& water, const WaveSet& set, glm::vec2 place, double time) {
    // Waves that move the surface by less than a hundredth of the others can be left out.
    const float smallest = 0.01f * set.typical_height;
    std::vector<std::pair<const Wave*, float>> waves;
    for (const Wave& wave : set.waves) {
        if (wave.height < smallest) continue;
        const double turned =
            std::fmod(static_cast<double>(wave.per_second) * time, glm::two_pi<double>());
        waves.push_back({&wave, wave.start - static_cast<float>(turned)});
    }
    // Points move sideways too, so look for the one that ends up here.
    glm::vec2 start = place;
    for (int i = 0; i < 5; ++i) {
        glm::vec2 aside(0.0f);
        for (const auto& [wave, now] : waves) {
            const float angle = wave->per_meter * glm::dot(wave->direction, start) + now;
            aside -= wave->direction * wave->height * std::sin(angle);
        }
        start = place - set.choppiness * wave_freedom(water, set, start) * aside;
    }
    WaterPoint result;
    glm::vec2 slope(0.0f);
    glm::vec2 stretch(1.0f);
    const float sideways = set.choppiness * wave_freedom(water, set, start);
    for (const auto& [wave, now] : waves) {
        const float angle = wave->per_meter * glm::dot(wave->direction, start) + now;
        const float steepness = wave->height * wave->per_meter;
        result.height += wave->height * std::cos(angle);
        slope -= wave->direction * steepness * std::sin(angle);
        stretch -= sideways * wave->direction * wave->direction * steepness * std::cos(angle);
    }
    slope /= glm::max(stretch, 0.2f);
    result.normal = glm::normalize(glm::vec3(-slope.x, 1.0f, -slope.y));
    return result;
}

glm::mat4 water_place(const glm::mat4& world) {
    const glm::vec2 side = glm::vec2(world[0].x, world[0].z);
    const glm::vec2 x = glm::length(side) > 1e-6f ? glm::normalize(side) : glm::vec2(1.0f, 0.0f);
    return {glm::vec4(x.x, 0.0f, x.y, 0.0f), glm::vec4(0.0f, 1.0f, 0.0f, 0.0f),
            glm::vec4(-x.y, 0.0f, x.x, 0.0f), world[3]};
}

}  // namespace kiln
