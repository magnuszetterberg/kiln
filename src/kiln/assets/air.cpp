#include "kiln/assets/air.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace kiln {
namespace {

// In kilometers.
constexpr float kGround = 6360.0f;
constexpr float kTop = 6460.0f;

}  // namespace

glm::vec3 light_through_air(glm::vec3 to_light, float haze) {
    constexpr int kSteps = 64;
    const float start = kGround + 0.01f;
    const float up = to_light.y;
    const float inside = start * start * (up * up - 1.0f);
    const float hits = inside + kGround * kGround;
    // The sun is half a degree wide, so it does not set all at once.
    const float visible = std::clamp(
        (glm::degrees(std::asin(std::clamp(up, -1.0f, 1.0f))) + 0.35f) / 0.5f, 0.0f, 1.0f);
    if (visible == 0.0f) return glm::vec3(0.0f);
    const float way =
        hits > 0.0f && up < 0.0f ? 1200.0f : -start * up + std::sqrt(inside + kTop * kTop);
    glm::vec3 lost(0.0f);
    float before = 0.0f;
    for (int i = 0; i < kSteps; ++i) {
        // Closer together near the ground, where most of the air is.
        const float share = static_cast<float>(i + 1) / kSteps;
        const float at = way * share * share;
        const float middle = 0.5f * (before + at);
        const float radius =
            std::sqrt(start * start + middle * middle + 2.0f * start * up * middle);
        const float height = std::max(radius - kGround, 0.0f);
        const float air = std::exp(-height / 8.0f);
        const float dust = haze * std::exp(-height / 1.2f);
        const float ozone = std::max(0.0f, 1.0f - std::abs(height - 25.0f) / 15.0f);
        lost += (at - before) *
                (air * glm::vec3(0.005802f, 0.013558f, 0.0331f) + dust * glm::vec3(0.00444f) +
                 ozone * glm::vec3(0.00065f, 0.001881f, 0.000085f));
        before = at;
    }
    return visible * glm::exp(-lost);
}

Daylight daylight(const Atmosphere& atmosphere) {
    const float hour = glm::radians((atmosphere.time - 12.0f) * 15.0f);
    const float latitude = glm::radians(atmosphere.latitude);
    // How far the axis of the Earth leans toward the sun.
    const float lean =
        glm::radians(-23.44f) * std::cos(glm::two_pi<float>() * (atmosphere.day + 10.0f) / 365.0f);
    const float east = -std::cos(lean) * std::sin(hour);
    const float up =
        std::sin(latitude) * std::sin(lean) + std::cos(latitude) * std::cos(lean) * std::cos(hour);
    const float north =
        std::cos(latitude) * std::sin(lean) - std::sin(latitude) * std::cos(lean) * std::cos(hour);
    const float turn = glm::radians(atmosphere.north);
    Daylight light;
    light.to_sun = glm::normalize(glm::vec3(east * std::cos(turn) - north * std::sin(turn), up,
                                            -north * std::cos(turn) - east * std::sin(turn)));
    light.to_moon = -light.to_sun;
    light.sunlight = glm::vec3(1.0f, 0.98f, 0.95f) * (5.5f * atmosphere.sunlight);
    // Much brighter than the real one, which is 400000 times darker than the sun.
    light.moonlight = glm::vec3(0.55f, 0.75f, 1.0f) * (0.1f * atmosphere.moonlight);
    light.sun_on_ground = light.sunlight * light_through_air(light.to_sun, atmosphere.haze);
    light.moon_on_ground = light.moonlight * light_through_air(light.to_moon, atmosphere.haze);
    return light;
}

}  // namespace kiln
