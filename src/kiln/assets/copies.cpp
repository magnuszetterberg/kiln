#include "kiln/assets/copies.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <utility>

#include "kiln/core/json.h"

namespace kiln {

glm::mat4 Copy::matrix() const {
    glm::mat4 matrix = glm::translate(glm::mat4(1.0f), position);
    matrix = glm::rotate(matrix, glm::radians(turn), glm::vec3(0, 1, 0));
    return glm::scale(matrix, glm::vec3(size));
}

void sort_by_place(std::vector<glm::mat4>& places) {
    glm::vec3 low(INFINITY);
    glm::vec3 high(-INFINITY);
    for (const glm::mat4& place : places) {
        low = glm::min(low, glm::vec3(place[3]));
        high = glm::max(high, glm::vec3(place[3]));
    }
    const glm::vec3 size = high - low;
    const float cell = std::max({size.x, size.y, size.z, 1e-6f}) / 1023.0f;
    // Along a line that visits every corner of a small cube before it goes on to the next one
    // (Morton 1966).
    const auto along = [&](const glm::mat4& place) {
        const glm::uvec3 steps((glm::vec3(place[3]) - low) / cell);
        uint32_t code = 0;
        for (uint32_t bit = 0; bit < 10; ++bit) {
            for (uint32_t axis = 0; axis < 3; ++axis) {
                code |= (steps[static_cast<int>(axis)] >> bit & 1u) << (bit * 3 + axis);
            }
        }
        return code;
    };
    std::vector<std::pair<uint32_t, uint32_t>> order;
    order.reserve(places.size());
    for (const glm::mat4& place : places) {
        order.emplace_back(along(place), static_cast<uint32_t>(order.size()));
    }
    std::sort(order.begin(), order.end());
    std::vector<glm::mat4> sorted;
    sorted.reserve(places.size());
    for (const auto& [code, index] : order) sorted.push_back(places[index]);
    places = std::move(sorted);
}

std::vector<Copy> load_copies(const std::filesystem::path& path, Errors& errors) {
    const Result<JsonDocument> loaded = load_json(path);
    if (!loaded.ok()) {
        errors.push_back(loaded.error());
        return {};
    }
    const JsonDocument& document = loaded.value();
    const std::string example = "write {\"copies\": [[x, y, z, turn, size], ...]}";
    if (!document.root.is_object() || document.root.size() != 1 ||
        !document.root.contains("copies") || !document.root["copies"].is_array()) {
        errors.push_back(
            document.error(document.root, "this file needs only a \"copies\" array", example));
        return {};
    }
    std::vector<Copy> copies;
    for (const Json& entry : document.root["copies"]) {
        float values[5] = {0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        bool good = entry.is_array() && entry.size() >= 3 && entry.size() <= 5;
        for (size_t i = 0; good && i < entry.size(); ++i) {
            good = entry[i].is_number();
            if (good) values[i] = entry[i].get<float>();
        }
        if (!good || values[4] <= 0.0f) {
            errors.push_back(document.error(
                entry, "a copy must be 3 to 5 numbers, and its size above 0", example));
            return {};
        }
        copies.push_back({{values[0], values[1], values[2]}, values[3], values[4]});
    }
    return copies;
}

}  // namespace kiln
