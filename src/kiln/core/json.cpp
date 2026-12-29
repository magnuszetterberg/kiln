#include "kiln/core/json.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr size_t kLineWidth = 100;

// Finds the first key that appears twice in one object. The JSON library would silently drop it.
class DuplicateKeyFinder final : public nlohmann::json_sax<Json> {
public:
    explicit DuplicateKeyFinder(std::istringstream& stream) : stream_(stream) {}

    bool null() override { return true; }
    bool boolean(bool) override { return true; }
    bool number_integer(number_integer_t) override { return true; }
    bool number_unsigned(number_unsigned_t) override { return true; }
    bool number_float(number_float_t, const string_t&) override { return true; }
    bool string(string_t&) override { return true; }
    bool binary(binary_t&) override { return true; }
    bool start_array(std::size_t) override { return true; }
    bool end_array() override { return true; }
    bool start_object(std::size_t) override {
        keys_.emplace_back();
        return true;
    }
    bool end_object() override {
        keys_.pop_back();
        return true;
    }
    bool key(string_t& name) override {
        if (keys_.back().insert(name).second) return true;
        duplicate = name;
        found = true;
        offset = static_cast<size_t>(stream_.rdbuf()->pubseekoff(0, std::ios::cur, std::ios::in));
        return false;
    }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override {
        return false;
    }

    bool found = false;
    std::string duplicate;
    size_t offset = 0;

private:
    std::istringstream& stream_;
    std::vector<std::set<std::string>> keys_;
};

std::string one_line(const Json& value) {
    if (!value.is_structured()) return value.dump();
    const bool is_object = value.is_object();
    std::string text(1, is_object ? '{' : '[');
    bool first = true;
    for (const auto& item : value.items()) {
        if (!first) text += ", ";
        first = false;
        if (is_object) text += Json(item.key()).dump() + ": ";
        text += one_line(item.value());
    }
    return text + (is_object ? '}' : ']');
}

int depth(const Json& value) {
    if (!value.is_structured()) return 0;
    int deepest = 0;
    for (const auto& item : value.items()) deepest = std::max(deepest, depth(item.value()));
    return deepest + 1;
}

void format_into(const Json& value, size_t indent, size_t column, std::string& out) {
    // Deeply nested values are always split, so adding to them later changes few lines.
    const std::string flat = one_line(value);
    if (!value.is_structured() || value.empty() ||
        (depth(value) <= 2 && column + flat.size() <= kLineWidth)) {
        out += flat;
        return;
    }
    const bool is_object = value.is_object();
    const std::string inner(indent + 2, ' ');
    out += is_object ? "{\n" : "[\n";
    bool first = true;
    for (const auto& item : value.items()) {
        if (!first) out += ",\n";
        first = false;
        const std::string key = is_object ? Json(item.key()).dump() + ": " : "";
        out += inner + key;
        format_into(item.value(), indent + 2, inner.size() + key.size() + 1, out);
    }
    out += "\n" + std::string(indent, ' ') + (is_object ? "}" : "]");
}

}  // namespace

int JsonDocument::line_of(const Json& value) const {
    return line_at(text, value.start_pos());
}

Error JsonDocument::error(const Json& value, std::string message, std::string hint) const {
    return Error{std::move(message), std::move(hint), file, line_of(value)};
}

Result<JsonDocument> parse_json(std::string text, std::string file) {
    JsonDocument document{std::move(file), std::move(text), {}};
    try {
        document.root = Json::parse(document.text);
    } catch (const Json::parse_error& error) {
        std::string reason = error.what();
        const size_t detail = reason.find(": ");
        if (detail != std::string::npos) reason = reason.substr(detail + 2);
        const size_t offset = error.byte > 0 ? error.byte - 1 : 0;
        return Error{"invalid JSON: " + reason, "fix the syntax at this line", document.file,
                     line_at(document.text, offset)};
    }
    std::istringstream stream(document.text);
    DuplicateKeyFinder finder(stream);
    Json::sax_parse(stream, &finder);
    if (finder.found) {
        return Error{"\"" + finder.duplicate + "\" appears twice in the same object",
                     "rename or remove one of them", document.file,
                     line_at(document.text, finder.offset - 1)};
    }
    return document;
}

Result<JsonDocument> load_json(const std::filesystem::path& path) {
    Result<std::string> text = read_file(path);
    if (!text.ok()) return text.error();
    return parse_json(std::move(text.value()), path.generic_string());
}

std::string format_json(const Json& value) {
    std::string text;
    format_into(value, 0, 0, text);
    return text + "\n";
}

Json number_to_json(float value) {
    constexpr float kExactIntegers = 16777216.0f;
    if (std::trunc(value) == value && std::abs(value) < kExactIntegers) {
        return static_cast<int64_t>(value);
    }
    std::array<char, 32> digits{};
    const auto written = std::to_chars(digits.data(), digits.data() + digits.size(), value);
    double exact = 0.0;
    decimal_from_chars(digits.data(), written.ptr, exact);
    return exact;
}

}  // namespace kiln
