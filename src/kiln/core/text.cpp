#include "kiln/core/text.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <numeric>
#ifdef __APPLE__
#include <xlocale.h>
#endif

namespace kiln {
namespace {

size_t edit_distance(std::string_view a, std::string_view b) {
    std::vector<size_t> row(b.size() + 1);
    std::iota(row.begin(), row.end(), size_t{0});
    for (size_t i = 1; i <= a.size(); ++i) {
        size_t diagonal = row[0];
        row[0] = i;
        for (size_t j = 1; j <= b.size(); ++j) {
            const size_t substitute = diagonal + (a[i - 1] == b[j - 1] ? 0 : 1);
            diagonal = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, substitute});
        }
    }
    return row[b.size()];
}

}  // namespace

Result<std::string> read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream || std::filesystem::is_directory(path)) {
        return Error{"cannot read file", "check that the path exists", path.generic_string()};
    }
    std::string text;
    std::error_code unknown;
    const uint64_t size = std::filesystem::file_size(path, unknown);
    if (!unknown && size > 0) {
        text.resize(size);
        stream.read(text.data(), static_cast<std::streamsize>(size));
        text.resize(static_cast<size_t>(stream.gcount()));
    }
    // More, if it has grown meanwhile, or is not a normal file.
    std::vector<char> part(size_t{1} << 16);
    while (stream.read(part.data(), static_cast<std::streamsize>(part.size())),
           stream.gcount() > 0) {
        text.append(part.data(), static_cast<size_t>(stream.gcount()));
    }
    return text;
}

std::optional<Error> write_file(const std::filesystem::path& path, std::string_view text) {
    std::error_code ignored;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ignored);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.close();
    if (stream.fail()) {
        return Error{"cannot write file", "check that the folder is writable",
                     path.generic_string()};
    }
    return std::nullopt;
}

std::string closest_match(std::string_view name, const std::vector<std::string>& candidates) {
    std::string best;
    size_t best_distance = std::max<size_t>(1, name.size() / 3) + 1;
    for (const std::string& candidate : candidates) {
        const size_t distance = edit_distance(name, candidate);
        if (distance < best_distance) {
            best_distance = distance;
            best = candidate;
        }
    }
    return best;
}

std::string suggest(std::string_view name, const std::vector<std::string>& candidates) {
    const std::string match = closest_match(name, candidates);
    if (!match.empty()) return "did you mean \"" + match + "\"?";
    if (candidates.empty()) return "there are none to choose from";
    std::string list = "valid names: ";
    constexpr size_t kMaxListed = 20;
    for (size_t i = 0; i < std::min(candidates.size(), kMaxListed); ++i) {
        list += (i == 0 ? "" : ", ") + candidates[i];
    }
    return candidates.size() > kMaxListed ? list + ", ..." : list;
}

int line_at(std::string_view text, size_t offset) {
    const std::string_view before = text.substr(0, std::min(offset, text.size()));
    return 1 + static_cast<int>(std::count(before.begin(), before.end(), '\n'));
}

std::string to_string(const Error& error) {
    std::string text;
    if (!error.file.empty()) {
        text += error.file;
        if (error.line > 0) text += ":" + std::to_string(error.line);
        text += ": ";
    }
    text += "error: " + error.message;
    if (!error.hint.empty()) text += " (" + error.hint + ")";
    return text;
}

std::string clean_utf8(std::string_view text) {
    std::string clean;
    clean.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        const auto byte = [&](size_t offset) -> uint32_t {
            return i + offset < text.size() ? static_cast<unsigned char>(text[i + offset]) : 0;
        };
        const uint32_t first = byte(0);
        const size_t length = first < 0x80           ? 1
                              : (first >> 5) == 0x06 ? 2
                              : (first >> 4) == 0x0E ? 3
                              : (first >> 3) == 0x1E ? 4
                                                     : 0;
        uint32_t character = length <= 1 ? first : first & (0x7Fu >> length);
        bool valid = length > 0;
        for (size_t k = 1; k < length; ++k) {
            valid = valid && (byte(k) >> 6) == 0x02;
            character = character << 6 | (byte(k) & 0x3F);
        }
        // Longer than needed, half of a UTF-16 pair, or beyond the last character.
        constexpr uint32_t kSmallest[] = {0, 0, 0x80, 0x800, 0x10000};
        valid = valid && character >= kSmallest[length] && character <= 0x10FFFF &&
                (character < 0xD800 || character > 0xDFFF);
        if (valid) {
            clean += text.substr(i, length);
        } else {
            append_utf8(clean, 0xFFFD);
        }
        i += valid ? length : 1;
    }
    return clean;
}

void append_utf8(std::string& text, char32_t character) {
    const auto add = [&](char32_t byte) { text += static_cast<char>(byte); };
    if (character < 0x80) {
        add(character);
    } else if (character < 0x800) {
        add(0xC0 | (character >> 6));
        add(0x80 | (character & 0x3F));
    } else if (character < 0x10000) {
        add(0xE0 | (character >> 12));
        add(0x80 | (character >> 6 & 0x3F));
        add(0x80 | (character & 0x3F));
    } else {
        add(0xF0 | (character >> 18));
        add(0x80 | (character >> 12 & 0x3F));
        add(0x80 | (character >> 6 & 0x3F));
        add(0x80 | (character & 0x3F));
    }
}

#ifdef __APPLE__
namespace {

template <typename Number>
std::from_chars_result read_decimal(const char* first, const char* last, Number& value,
                                    Number (*read)(const char*, char**, locale_t)) {
    // The function below also takes spaces, a plus, and other notations, and needs an end.
    const auto belongs = [](char letter) {
        return (letter >= '0' && letter <= '9') || letter == '.' || letter == '-' ||
               letter == '+' || letter == 'e' || letter == 'E';
    };
    const std::string number(first, std::find_if_not(first, last, belongs));
    if (number.starts_with('+')) return {first, std::errc::invalid_argument};
    char* stop = nullptr;
    errno = 0;
    // No locale means the one of C, where decimals always start with a point.
    const Number result = read(number.c_str(), &stop, nullptr);
    if (stop == number.c_str()) return {first, std::errc::invalid_argument};
    const char* const next = first + (stop - number.c_str());
    // Very small numbers are also reported, but only those that become 0 are lost.
    if (errno == ERANGE && (result == Number{0} || std::isinf(result))) {
        return {next, std::errc::result_out_of_range};
    }
    value = result;
    return {next, std::errc()};
}

}  // namespace

std::from_chars_result decimal_from_chars(const char* first, const char* last, float& value) {
    return read_decimal(first, last, value, strtof_l);
}

std::from_chars_result decimal_from_chars(const char* first, const char* last, double& value) {
    return read_decimal(first, last, value, strtod_l);
}
#else
namespace {

// Visual C++ also changes the value when a number is too large or too small, so it gets a copy.
template <typename Number>
std::from_chars_result read_decimal(const char* first, const char* last, Number& value) {
    Number number = value;
    const std::from_chars_result result = std::from_chars(first, last, number);
    if (result.ec == std::errc()) value = number;
    return result;
}

}  // namespace

std::from_chars_result decimal_from_chars(const char* first, const char* last, float& value) {
    return read_decimal(first, last, value);
}

std::from_chars_result decimal_from_chars(const char* first, const char* last, double& value) {
    return read_decimal(first, last, value);
}
#endif

}  // namespace kiln
