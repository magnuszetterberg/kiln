#include "kiln/assets/grass.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <vector>

namespace kiln {
namespace {

// Tufts are not larger than about 25 cm, so that they follow the ground and the layers on it.
constexpr float kLargestTuft = 0.0625f;  // square meters
constexpr float kMostBlades = 32.0f;
// Each blade has this many parts, one above the other. The last one ends in a point.
constexpr uint32_t kParts = 4;

// What each simpler level leaves out.
struct Step {
    float error = 0.0f;
    uint32_t parts = kParts;  // of each blade
    uint32_t blades = 0;
};

std::vector<Step> steps_of(const GrassTuft& tuft) {
    // How far the middle of a curve is from a straight line gets four times smaller with every
    // split. The wind bends blades too.
    const float curve = tuft.height * (0.03f + 0.05f * std::min(tuft.bend, 1.0f));
    std::vector<Step> cuts = {{curve * 0.25f, 2, 0}, {curve, 1, 0}};
    // From this error on, grass.glsl gives all blades from this one on no width.
    for (uint32_t blades = tuft.blades() / 2; blades >= 4; blades /= 2) {
        const float share = static_cast<float>(blades) / static_cast<float>(tuft.blades());
        cuts.push_back({1.4f * 1.25f * 0.5f * tuft.width / share, 0, blades});
    }
    std::sort(cuts.begin(), cuts.end(),
              [](const Step& a, const Step& b) { return a.error < b.error; });
    // Each step has the cuts of those before it.
    uint32_t parts = kParts;
    uint32_t blades = tuft.blades();
    for (Step& cut : cuts) {
        if (cut.parts > 0) parts = cut.parts;
        if (cut.blades > 0) blades = cut.blades;
        cut.parts = parts;
        cut.blades = blades;
    }
    return cuts;
}

}  // namespace

uint32_t GrassTuft::blades() const {
    return static_cast<uint32_t>(std::clamp(std::round(density * kLargestTuft), 1.0f, kMostBlades));
}

float GrassTuft::radius() const {
    return 0.75f / std::sqrt(tufts());
}

Geometry make_grass_tuft(const GrassTuft& tuft) {
    const uint32_t blades = tuft.blades();
    std::vector<Step> steps = steps_of(tuft);
    uint8_t code = 0;
    std::vector<uint8_t> codes;
    for (const Step& step : steps) {
        code = std::max(slide_code(step.error), static_cast<uint8_t>(code + 1));
        codes.push_back(code);
    }

    // Row 0 is the ground, and row kParts the tip. Sides are 0 and 1.
    constexpr uint32_t kSides = 2;
    constexpr uint32_t kPoints = kParts * kSides + 1;
    const auto old_number = [](uint32_t blade, uint32_t row, uint32_t side) {
        return blade * kPoints + row * kSides + (row == kParts ? 0 : side);
    };
    const auto is_in = [&](const Step& step, uint32_t blade, uint32_t row) {
        return blade < step.blades && row % (kParts / step.parts) == 0;
    };
    // Simple levels only need the first vertices.
    constexpr uint32_t kNone = UINT32_MAX;
    std::vector<uint32_t> numbers(size_t{blades} * kPoints, kNone);
    uint32_t next = 0;
    std::vector<uint32_t> counts(steps.size());
    const auto give_numbers = [&](const Step& step) {
        for (uint32_t blade = 0; blade < blades; ++blade) {
            for (uint32_t row = 0; row <= kParts; ++row) {
                if (!is_in(step, blade, row)) continue;
                for (uint32_t side = 0; side < (row == kParts ? 1 : kSides); ++side) {
                    uint32_t& number = numbers[old_number(blade, row, side)];
                    if (number == kNone) number = next++;
                }
            }
        }
    };
    const Step whole{0.0f, kParts, blades};
    for (size_t i = steps.size(); i-- > 0;) {
        give_numbers(steps[i]);
        counts[i] = next;
    }
    give_numbers(whole);

    Geometry mesh;
    mesh.vertices.resize(next);
    mesh.slides.resize(next);
    for (uint32_t blade = 0; blade < blades; ++blade) {
        // Spread evenly over a circle, also when only the first ones are left: the share of the
        // circle that is closer to the middle has the bits of the number in reverse order.
        float share = 0.5f / static_cast<float>(blades);
        float half = 0.5f;
        for (uint32_t bits = blade; bits > 0; bits >>= 1, half *= 0.5f) {
            if ((bits & 1u) != 0) share += half;
        }
        const float away = tuft.radius() * std::sqrt(std::min(share, 1.0f));
        const float angle = static_cast<float>(blade) * glm::pi<float>() * (3.0f - std::sqrt(5.0f));
        for (uint32_t row = 0; row <= kParts; ++row) {
            const float up = static_cast<float>(row) / static_cast<float>(kParts);
            for (uint32_t side = 0; side < (row == kParts ? 1 : kSides); ++side) {
                const uint32_t number = numbers[old_number(blade, row, side)];
                Vertex& vertex = mesh.vertices[number];
                vertex.position = {away * std::cos(angle), up * tuft.height,
                                   away * std::sin(angle)};
                vertex.normal = {0.0f, 0.0f, 1.0f};
                vertex.u = row == kParts ? 0.0f : side == 0 ? -1.0f : 1.0f;
                vertex.v = static_cast<float>(blade);
                Slide& slide = mesh.slides[number];
                slide.target = number;
                for (size_t i = 0; i < steps.size(); ++i) {
                    if (row % (kParts / steps[i].parts) == 0) continue;
                    // Down to the next row that is left.
                    const uint32_t gap = kParts / steps[i].parts;
                    const uint32_t down = row / gap * gap;
                    slide = {numbers[old_number(blade, down, side)], codes[i]};
                    break;
                }
            }
        }
    }
    const auto triangles_of = [&](const Step& step) {
        std::vector<uint32_t> indices;
        const uint32_t gap = kParts / step.parts;
        for (uint32_t blade = 0; blade < step.blades; ++blade) {
            for (uint32_t row = 0; row < kParts; row += gap) {
                const uint32_t left = numbers[old_number(blade, row, 0)];
                const uint32_t right = numbers[old_number(blade, row, 1)];
                const uint32_t above = numbers[old_number(blade, row + gap, 0)];
                if (row + gap == kParts) {
                    indices.insert(indices.end(), {left, right, above});
                    continue;
                }
                const uint32_t beside = numbers[old_number(blade, row + gap, 1)];
                indices.insert(indices.end(), {left, right, above, above, right, beside});
            }
        }
        return indices;
    };
    mesh.indices = triangles_of(whole);
    for (size_t i = 0; i < steps.size(); ++i) {
        mesh.levels.push_back({triangles_of(steps[i]), slide_error(codes[i]), counts[i]});
    }
    return mesh;
}

TexturedMaterial grass_material(const GrassTuft& tuft, const GrassLook& look, float max_slope) {
    TexturedMaterial material;
    material.base_color = look.dry_color;
    material.roughness = look.roughness;
    material.double_sided = true;
    material.finish = Finish::kLeaf;
    material.finish_strength = look.translucency;
    // Blades can lie down, and those next to the middle of a tuft follow the ground.
    const float steepest = std::tan(glm::radians(std::min(max_slope, 70.0f)));
    material.reach = 1.2f * tuft.height + tuft.radius() * steepest;
    material.custom = CustomShader::grass();
    if (material.custom == nullptr) return material;
    const float turn = glm::radians(look.wind_direction);
    material.parameters = {{"height", tuft.height},
                           {"width", 0.5f * tuft.width},
                           {"bend", tuft.bend},
                           {"clumping", look.clumping},
                           {"clump_size", look.clump_size},
                           {"wind", std::min(look.wind / 12.0f, 1.5f)},
                           {"wind_x", -std::sin(turn)},
                           {"wind_z", -std::cos(turn)},
                           {"dry", look.dry},
                           {"low_r", look.color.r},
                           {"low_g", look.color.g},
                           {"low_b", look.color.b},
                           {"tip_r", look.tip_color.r},
                           {"tip_g", look.tip_color.g},
                           {"tip_b", look.tip_color.b},
                           {"blades", static_cast<float>(tuft.blades())}};
    material.custom_values = material.custom->values(material.parameters);
    return material;
}

void make_plain_grass(TexturedMaterial& material) {
    for (const char* name : {"low_r", "low_g", "low_b", "tip_r", "tip_g", "tip_b"}) {
        material.parameters[name] = 0.8f;
    }
    material.parameters["dry"] = 0.0f;
    if (material.custom) material.custom_values = material.custom->values(material.parameters);
}

}  // namespace kiln
