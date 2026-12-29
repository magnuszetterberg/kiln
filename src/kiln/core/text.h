#pragma once

#include <charconv>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

Result<std::string> read_file(const std::filesystem::path& path);
std::optional<Error> write_file(const std::filesystem::path& path, std::string_view text);

// "file:line: error: message (hint)", without the parts that are empty.
std::string to_string(const Error& error);

// The candidate most similar to name, or an empty string if none is close.
std::string closest_match(std::string_view name, const std::vector<std::string>& candidates);

// "did you mean "x"?" if a candidate is close, otherwise the list of valid names.
std::string suggest(std::string_view name, const std::vector<std::string>& candidates);

// The text with everything that is not UTF-8 replaced, because JSON and terminals cannot have it.
std::string clean_utf8(std::string_view text);

void append_utf8(std::string& text, char32_t character);

// std::from_chars for numbers with decimals, which macOS only has since version 26.
std::from_chars_result decimal_from_chars(const char* first, const char* last, float& value);
std::from_chars_result decimal_from_chars(const char* first, const char* last, double& value);

// The 1-based line that contains a byte offset.
int line_at(std::string_view text, size_t offset);

}  // namespace kiln
