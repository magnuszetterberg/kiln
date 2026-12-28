#include "kiln/scene/extension_values.h"

#include <algorithm>
#include <cmath>

#include "kiln/core/text.h"

namespace kiln {
namespace {

constexpr int kMaxDepth = 16;

uint32_t size_of(size_t count) {
    return static_cast<uint32_t>(count);
}

}  // namespace

kiln_value ValueStore::text(std::string_view text) {
    const std::string& kept = texts_.emplace_back(text);
    kiln_value value{KILN_TEXT, size_of(kept.size()), {}};
    value.as.text = kept.c_str();
    return value;
}

kiln_value* ValueStore::items(size_t count) {
    return items_.emplace_back(count, kiln_value{}).data();
}

kiln_entry* ValueStore::entries(size_t count) {
    return entries_.emplace_back(count, kiln_entry{}).data();
}

void ValueStore::clear() {
    texts_.clear();
    items_.clear();
    entries_.clear();
    entities_.clear();
    hits_.clear();
}

std::string ValueStore::copy(const kiln_value& from, kiln_value& to, int depth) {
    if (depth > kMaxDepth) return "is nested too deeply";
    to = from;
    switch (from.type) {
        case KILN_NOTHING:
        case KILN_TRUTH:
        case KILN_NUMBER:
        case KILN_VECTOR:
        case KILN_ENTITY:
            return {};
        case KILN_TEXT:
            if (from.as.text == nullptr && from.count > 0) return "has a text that is null";
            to = from.count > 0 ? text({from.as.text, from.count}) : text({});
            return {};
        case KILN_LIST: {
            if (from.as.items == nullptr && from.count > 0) return "has a list that is null";
            kiln_value* copies = items(from.count);
            to.as.items = copies;
            for (uint32_t i = 0; i < from.count; ++i) {
                const std::string problem = copy(from.as.items[i], copies[i], depth + 1);
                if (!problem.empty()) return problem;
            }
            return {};
        }
        case KILN_TABLE: {
            if (from.as.entries == nullptr && from.count > 0) return "has a table that is null";
            kiln_entry* copies = entries(from.count);
            to.as.entries = copies;
            for (uint32_t i = 0; i < from.count; ++i) {
                const kiln_entry& entry = from.as.entries[i];
                if (entry.name == nullptr) return "has a table with a name that is null";
                copies[i].name = text(entry.name).as.text;
                const std::string problem = copy(entry.value, copies[i].value, depth + 1);
                if (!problem.empty()) return problem;
            }
            return {};
        }
        default:
            return "has the type " + std::to_string(from.type) + ", which does not exist";
    }
}

kiln_value ValueStore::from_json(const Json& json, bool vector) {
    kiln_value value{};
    if (vector) {
        value.type = KILN_VECTOR;
        for (size_t i = 0; i < 3; ++i) value.as.vector[i] = json[i].get<float>();
    } else if (json.is_boolean()) {
        value.type = KILN_TRUTH;
        value.as.truth = json.get<bool>() ? 1 : 0;
    } else if (json.is_number()) {
        value.type = KILN_NUMBER;
        value.as.number = json.get<double>();
    } else if (json.is_string()) {
        value = text(json.get_ref<const std::string&>());
    } else if (json.is_array()) {
        kiln_value* list = items(json.size());
        for (size_t i = 0; i < json.size(); ++i) list[i] = from_json(json[i], false);
        value.type = KILN_LIST;
        value.count = size_of(json.size());
        value.as.items = list;
    } else if (json.is_object()) {
        kiln_entry* table = entries(json.size());
        size_t index = 0;
        for (const auto& item : json.items()) {
            table[index].name = text(item.key()).as.text;
            table[index++].value = from_json(item.value(), false);
        }
        value.type = KILN_TABLE;
        value.count = size_of(json.size());
        value.as.entries = table;
    }
    return value;
}

std::string value_to_json(const kiln_value& value, Json& json) {
    switch (value.type) {
        case KILN_TRUTH:
            json = value.as.truth != 0;
            return {};
        case KILN_NUMBER: {
            const double number = value.as.number;
            if (!std::isfinite(number)) return "must be a finite number";
            constexpr double kExactIntegers = 9007199254740992.0;
            if (std::trunc(number) == number && std::abs(number) <= kExactIntegers) {
                json = static_cast<int64_t>(number);
            } else {
                json = number;
            }
            return {};
        }
        case KILN_TEXT: {
            const std::string text(value.as.text, value.count);
            if (clean_utf8(text) != text) return "must be a text in UTF-8";
            json = text;
            return {};
        }
        case KILN_VECTOR:
            json = Json::array();
            for (const float part : value.as.vector) {
                if (!std::isfinite(part)) return "must have finite numbers";
                json.push_back(number_to_json(part));
            }
            return {};
        case KILN_LIST:
            json = Json::array();
            for (uint32_t i = 0; i < value.count; ++i) {
                const std::string problem =
                    value_to_json(value.as.items[i], json.emplace_back(nullptr));
                if (!problem.empty()) return problem;
            }
            return {};
        case KILN_TABLE:
            json = Json::object();
            for (uint32_t i = 0; i < value.count; ++i) {
                const kiln_entry& entry = value.as.entries[i];
                const std::string problem =
                    value_to_json(entry.value, json[clean_utf8(entry.name)]);
                if (!problem.empty()) return problem;
            }
            return {};
        case KILN_ENTITY:
            return "cannot be an entity. Use its name";
        default:
            json = nullptr;
            return {};
    }
}

}  // namespace kiln
