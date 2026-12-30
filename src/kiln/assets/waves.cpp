#include "kiln/assets/waves.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "kiln/core/hash.h"

namespace kiln {
namespace {

constexpr float kGravity = 9.81f;
constexpr float kRipples = 14.3f;  // frequency of waves that are 0.3 meters long
// The waves of the largest size are few, so that boats can know all of them.
constexpr uint32_t kLongWaves = 48;
constexpr uint32_t kDirections = 3;
// The longest wave of a size repeats this often in a tile.
constexpr float kFewest = 4.0f;
constexpr float kMost = static_cast<float>(kMostRepeats);
// Not a whole number, so that tiles of different sizes do not end in the same place. The shortest
// waves of a size are as long as the longest of the next.
constexpr float kNextSize = 9.7f;
// Boats know waves until the others together move the surface by this share of its usual height, or
// until there are too many.
constexpr float kUnknownShare = 0.04f;
constexpr size_t kMostLarge = 128;

// The same for the same numbers, from 0 to less than 1.
float random(uint32_t wave, uint32_t which) {
    const uint64_t hash = mix_hash(mix_hash(0, wave), which);
    return static_cast<float>(hash >> 40) / static_cast<float>(1 << 24);
}

// Energy of waves with a frequency, for wind that blew over this much water (Hasselmann 1973).
struct Spectrum {
    float peak;     // radians per second
    float scale;    // called alpha in the literature
    float alike;    // how many of the waves have the frequency of the peak, called gamma
    float ripples;  // like scale, for the shortest waves

    Spectrum(float wind, float fetch)
        : peak(22.0f * std::cbrt(kGravity * kGravity / (wind * fetch))),
          scale(0.076f * std::pow(wind * wind / (fetch * kGravity), 0.22f)) {
        // The sea stops growing at some point (Pierson and Moskowitz 1964). Its waves are then not
        // as much alike.
        const float grown = 0.855f * kGravity / wind;
        alike = std::lerp(1.0f, 3.3f, std::clamp(peak / grown - 1.0f, 0.0f, 1.0f));
        peak = std::max(peak, grown);
        scale = std::max(scale, 0.0081f);
        // What the slopes of clean water vary more than those with oil, over all shorter waves.
        ripples = std::max((0.00356f * wind - 0.005f) / 2.05f, 0.0081f);
    }
    float at(float frequency) const {
        const float width = frequency <= peak ? 0.07f : 0.09f;
        const float off = (frequency - peak) / (width * peak);
        const auto blend = [](float from, float to, float low, float high, float value) {
            const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
            return std::lerp(from, to, t * t * (3.0f - 2.0f * t));
        };
        // A sea that still grows is steeper, up to waves much shorter than the longest. Those of a
        // pond would be too steep.
        float height = blend(scale, std::min(scale, 0.016f), 1.2f, 3.0f, frequency / peak);
        height = blend(height, 0.0081f, 3.0f, 8.0f, frequency / peak);
        // Photos of the glitter of the sun show that waves shorter than about a hand get steeper
        // with more wind (Cox and Munk 1954, on water with and without oil, which removes them).
        height = blend(height, ripples, 0.7f, 2.0f, frequency / kRipples);
        return height * kGravity * kGravity / std::pow(frequency, 5.0f) *
               std::exp(-1.25f * std::pow(peak / frequency, 4.0f)) *
               std::pow(alike, std::exp(-0.5f * off * off));
    }
};

// How the energy of waves with one frequency is spread over directions, as measured by Hasselmann,
// Dunckel, and Ewing (1980). Long waves follow the wind, and short ones go nearly everywhere.
class Spread {
public:
    Spread(float frequency, float peak, float wind) {
        const float relative = frequency / peak;
        const float falling = -2.33f - 1.45f * (wind * peak / kGravity - 1.17f);
        narrow_ = relative <= 1.0f ? 6.97f * std::pow(relative, 4.06f)
                                   : 9.77f * std::pow(relative, falling);
        // The sum over all directions is 1.
        scale_ = std::exp(std::lgamma(narrow_ + 1.0f) - std::lgamma(narrow_ + 0.5f)) /
                 (2.0f * std::sqrt(glm::pi<float>()));
    }
    // For the cosine of the angle to the wind.
    float at(float cosine) const {
        return scale_ * std::pow(std::max(0.5f + 0.5f * cosine, 0.0f), narrow_);
    }

private:
    float narrow_;
    float scale_;
};

// A wave that repeats this often in the tile of a size, without its height and start.
Wave wave_with(uint32_t size, glm::ivec2 count, float tile) {
    Wave wave;
    wave.size = size;
    wave.count = count;
    const glm::vec2 whole(count);
    const glm::vec2 turn = wave_turn(size);
    wave.direction = glm::normalize(
        glm::vec2(turn.x * whole.x - turn.y * whole.y, turn.y * whole.x + turn.x * whole.y));
    wave.per_meter = glm::two_pi<float>() * glm::length(whole) / tile;
    // How fast deep water carries a wave of this length.
    wave.turns =
        static_cast<uint32_t>(std::round(std::sqrt(kGravity * wave.per_meter) *
                                         static_cast<float>(kWavePeriod) / glm::two_pi<float>()));
    return wave;
}

// Few waves that have the energy of all long ones.
void add_long_waves(const Spectrum& spectrum, float toward, float strength, float tile,
                    std::vector<Wave>& waves) {
    // Also the few that are longer than usual.
    constexpr float kLongest = 2.0f;
    const float steps = static_cast<float>(kLongWaves / kDirections);
    const float growth = std::pow(kMost / kLongest, 1.0f / steps);
    const auto frequency_of = [&](float count) {
        return std::sqrt(kGravity * glm::two_pi<float>() * count / tile);
    };
    for (uint32_t i = 0; i < kLongWaves; ++i) {
        const float low = kLongest * std::pow(growth, static_cast<float>(i / kDirections));
        const float count = low * std::pow(growth, random(i, 0));
        // Evenly spread over what a spread of the cosine squared to both sides of the wind has.
        const float share =
            (static_cast<float>(i % kDirections) + random(i, 1)) / static_cast<float>(kDirections);
        float side = 0.0f;
        for (int step = 0; step < 8; ++step) {
            side -= (side / glm::pi<float>() + std::sin(2.0f * side) / glm::two_pi<float>() + 0.5f -
                     share) /
                    std::max(2.0f / glm::pi<float>() * std::cos(side) * std::cos(side), 0.1f);
            side = std::clamp(side, -1.5f, 1.5f);
        }
        const glm::vec2 along(-std::sin(toward + side), -std::cos(toward + side));
        const glm::vec2 turn = wave_turn(0);
        const glm::vec2 on_tile(turn.x * along.x + turn.y * along.y,
                                -turn.y * along.x + turn.x * along.y);
        glm::ivec2 whole = glm::clamp(glm::ivec2(glm::round(on_tile * count)),
                                      glm::ivec2(-kMostRepeats), glm::ivec2(kMostRepeats));
        if (whole == glm::ivec2(0)) whole.x = 1;
        Wave wave = wave_with(0, whole, tile);
        wave.start = glm::two_pi<float>() * random(i, 2);
        const float band = frequency_of(low * growth) - frequency_of(low);
        wave.height = strength * std::sqrt(2.0f * spectrum.at(frequency_of(count)) * band /
                                           static_cast<float>(kDirections));
        // Two waves in the same cell would add up to a higher or lower one, depending on where they
        // start. Together they keep their energy.
        const auto same = std::find_if(waves.begin(), waves.end(), [&](const Wave& other) {
            return other.count == wave.count;
        });
        if (same == waves.end()) {
            waves.push_back(wave);
        } else {
            same->height = std::hypot(same->height, wave.height);
        }
    }
}

// One wave for each cell of a size, with random heights, as at sea (Tessendorf 2004).
void add_all_waves(const Spectrum& spectrum, uint32_t size, glm::vec2 along, float wind,
                   float strength, float tile, std::vector<Wave>& waves) {
    const float between = glm::two_pi<float>() / tile;  // cells, in radians per meter
    for (int z = -kMostRepeats; z <= kMostRepeats; ++z) {
        for (int x = -kMostRepeats; x <= kMostRepeats; ++x) {
            const float count = glm::length(glm::vec2(x, z));
            if (count < kFewest || count >= std::min(kFewest * kNextSize, kMost)) continue;
            Wave wave = wave_with(size, {x, z}, tile);
            const float frequency = std::sqrt(kGravity * wave.per_meter);
            const float energy =
                spectrum.at(frequency) *
                Spread(frequency, spectrum.peak, wind).at(glm::dot(wave.direction, along)) * 0.5f *
                frequency / (wave.per_meter * wave.per_meter) * between * between;
            const uint32_t id = kLongWaves + size * kWaveCells + wave_cell({x, z});
            wave.start = glm::two_pi<float>() * random(id, 2);
            wave.height =
                strength * std::sqrt(-2.0f * energy * std::log(1.0f - 0.9999f * random(id, 0)));
            waves.push_back(wave);
        }
    }
}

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
    set.tiles[0] = std::max(5.0f * longest, 8.0f);
    const float toward = glm::radians(water.direction);
    // Water with direction 0 has waves that move along -Z.
    const glm::vec2 along(-std::sin(toward), -std::cos(toward));
    // Without wind, water is flat.
    const float strength = water.waves * std::min(water.wind / 0.5f, 1.0f);
    std::vector<Wave> waves;
    waves.reserve(kLongWaves + (kWaveSizes - 1) * kWaveCells);
    add_long_waves(spectrum, toward, strength, set.tiles[0], waves);
    for (uint32_t size = 1; size < kWaveSizes; ++size) {
        set.tiles[size] = set.tiles[size - 1] / kNextSize;
        add_all_waves(spectrum, size, along, wind, strength, set.tiles[size], waves);
    }
    set.cells.resize(size_t{kWaveSizes} * kWaveCells);
    double energy = 0.0;
    for (const Wave& wave : waves) {
        set.cells[size_t{wave.size} * kWaveCells + wave_cell(wave.count)] = {
            wave.height * glm::vec2(std::cos(wave.start), std::sin(wave.start)), wave.turns};
        energy += 0.5 * static_cast<double>(wave.height) * static_cast<double>(wave.height);
    }
    set.typical_height = static_cast<float>(std::sqrt(energy));
    // Equal heights keep their order, so that all machines have the same list.
    std::stable_sort(waves.begin(), waves.end(),
                     [](const Wave& a, const Wave& b) { return a.height > b.height; });
    const double enough = energy * static_cast<double>(kUnknownShare * kUnknownShare);
    for (const Wave& wave : waves) {
        if (energy <= enough || set.large.size() == kMostLarge) break;
        set.large.push_back(wave);
        energy -= 0.5 * static_cast<double>(wave.height) * static_cast<double>(wave.height);
    }
    return set;
}

float wave_freedom(const Water& water, const WaveSet& set, glm::vec2 place) {
    const glm::vec2 inside = 0.5f * glm::vec2(water.width, water.length) - glm::abs(place);
    const float room = 4.0f * set.typical_height + 0.01f;
    return std::clamp(std::min(inside.x, inside.y) / room, 0.0f, 1.0f);
}

WaterPoint waves_at(const Water& water, const WaveSet& set, glm::vec2 place, double time) {
    const double part = std::fmod(time, kWavePeriod) / kWavePeriod;
    std::vector<std::pair<const Wave*, float>> waves;
    waves.reserve(set.large.size());
    for (const Wave& wave : set.large) {
        const double turned = std::fmod(static_cast<double>(wave.turns) * part, 1.0);
        waves.push_back({&wave, wave.start - glm::two_pi<float>() * static_cast<float>(turned)});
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
