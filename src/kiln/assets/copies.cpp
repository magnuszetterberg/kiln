#include "kiln/assets/copies.h"

#include <glm/gtc/matrix_transform.hpp>

#include "kiln/core/json.h"

namespace kiln {

glm::mat4 Copy::matrix() const {
    glm::mat4 matrix = glm::translate(glm::mat4(1.0f), position);
    matrix = glm::rotate(matrix, glm::radians(turn), glm::vec3(0, 1, 0));
    return glm::scale(matrix, glm::vec3(size));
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
