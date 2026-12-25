#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>

#include "kiln/core/result.h"

namespace kiln {

using Json = nlohmann::ordered_json;

// A parsed JSON file that remembers where each value came from.
struct JsonDocument {
    std::string file;
    std::string text;
    Json root;

    int line_of(const Json& value) const;
    Error error(const Json& value, std::string message, std::string hint = {}) const;
};

// Rejects invalid JSON and repeated keys.
Result<JsonDocument> parse_json(std::string text, std::string file);
Result<JsonDocument> load_json(const std::filesystem::path& path);

// Kiln's canonical layout: values that fit on one line stay on one line.
std::string format_json(const Json& value);

// A float written with the fewest digits that read back to the same value.
Json number_to_json(float value);

}  // namespace kiln
