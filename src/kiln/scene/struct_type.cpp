#include "kiln/scene/struct_type.h"

#include <cmath>
#include <limits>

#include "kiln/core/text.h"

namespace kiln {
namespace {

std::string format_number(float value) {
    return number_to_json(value).dump();
}

std::string read_number(const Json& json, const FieldRules& rules, float& out) {
    if (!json.is_number()) return "must be a number";
    const double wide = json.get<double>();
    if (std::abs(wide) > static_cast<double>(std::numeric_limits<float>::max())) {
        return "is too large";
    }
    const float value = static_cast<float>(wide);
    if (rules.min && value < *rules.min) return "must be at least " + format_number(*rules.min);
    if (rules.max && value > *rules.max) return "must be at most " + format_number(*rules.max);
    out = value;
    return {};
}

}  // namespace

const Field* StructType::find(const std::string& field) const {
    for (const Field& candidate : fields) {
        if (candidate.name == field) return &candidate;
    }
    return nullptr;
}

std::vector<std::string> StructType::field_names() const {
    std::vector<std::string> names;
    for (const Field& field : fields) names.push_back(field.name);
    return names;
}

void read_struct(const StructType& type, void* object, const Json& json,
                 const JsonDocument& document, Errors& errors, bool may_be_partial) {
    if (!json.is_object()) {
        errors.push_back(document.error(json, type.name + " must be an object",
                                        "write it as {\"field\": value}"));
        return;
    }
    for (const auto& item : json.items()) {
        const Field* field = type.find(item.key());
        if (field == nullptr) {
            errors.push_back(document.error(item.value(),
                                            type.name + " has no field \"" + item.key() + "\"",
                                            suggest(item.key(), type.field_names())));
            continue;
        }
        const std::string problem = field->read(object, item.value());
        if (!problem.empty()) {
            errors.push_back(document.error(
                item.value(),
                type.name + "." + field->name + " " + problem + ", got " + item.value().dump(),
                field->doc));
        }
    }
    if (may_be_partial) return;
    for (const Field& field : type.fields) {
        if (field.rules.required && !json.contains(field.name)) {
            errors.push_back(
                document.error(json, type.name + "." + field.name + " is missing", field.doc));
        }
    }
}

Json write_struct(const StructType& type, const void* object) {
    Json json = Json::object();
    for (const Field& field : type.fields) {
        Json value = field.write(object);
        if (field.rules.required || value != field.default_value) {
            json[field.name] = std::move(value);
        }
    }
    return json;
}

Json struct_schema(const StructType& type) {
    Json fields = Json::object();
    for (const Field& field : type.fields) {
        Json entry = {{"type", field.type}};
        if (!field.options.empty()) entry["options"] = field.options;
        if (field.rules.required) {
            entry["required"] = true;
        } else {
            entry["default"] = field.default_value;
        }
        if (field.rules.min) entry["min"] = number_to_json(*field.rules.min);
        if (field.rules.max) entry["max"] = number_to_json(*field.rules.max);
        entry["doc"] = field.doc;
        fields[field.name] = std::move(entry);
    }
    return {{"doc", type.doc}, {"fields", std::move(fields)}};
}

std::string ValueTraits<bool>::read(const Json& json, const FieldRules&, bool& out) {
    if (!json.is_boolean()) return "must be true or false";
    out = json.get<bool>();
    return {};
}
Json ValueTraits<bool>::write(const bool& value) {
    return value;
}

std::string ValueTraits<int>::read(const Json& json, const FieldRules& rules, int& out) {
    if (!json.is_number_integer()) return "must be a whole number";
    float checked = 0.0f;
    const std::string problem = read_number(json, rules, checked);
    if (!problem.empty()) return problem;
    const int64_t wide = json.get<int64_t>();
    if (wide < std::numeric_limits<int>::min() || wide > std::numeric_limits<int>::max()) {
        return "is too large";
    }
    out = static_cast<int>(wide);
    return {};
}
Json ValueTraits<int>::write(const int& value) {
    return value;
}

std::string ValueTraits<float>::read(const Json& json, const FieldRules& rules, float& out) {
    return read_number(json, rules, out);
}
Json ValueTraits<float>::write(const float& value) {
    return number_to_json(value);
}

std::string ValueTraits<glm::vec3>::read(const Json& json, const FieldRules& rules,
                                         glm::vec3& out) {
    if (!json.is_array() || json.size() != 3) return "must be an array of 3 numbers";
    glm::vec3 value{0.0f};
    for (int i = 0; i < 3; ++i) {
        const std::string problem = read_number(json[static_cast<size_t>(i)], rules, value[i]);
        if (!problem.empty()) return "element " + std::to_string(i) + " " + problem;
    }
    out = value;
    return {};
}
Json ValueTraits<glm::vec3>::write(const glm::vec3& value) {
    return Json::array({number_to_json(value.x), number_to_json(value.y), number_to_json(value.z)});
}

std::string ValueTraits<std::string>::read(const Json& json, const FieldRules& rules,
                                           std::string& out) {
    if (!json.is_string()) return "must be a string";
    if (rules.required && json.get_ref<const std::string&>().empty()) return "must not be empty";
    out = json.get<std::string>();
    return {};
}
Json ValueTraits<std::string>::write(const std::string& value) {
    return value;
}

std::string ValueTraits<std::vector<std::string>>::read(const Json& json, const FieldRules&,
                                                        std::vector<std::string>& out) {
    std::vector<std::string> list;
    if (!json.is_array()) return "must be a list of strings";
    for (const Json& name : json) {
        if (!name.is_string()) return "must be a list of strings";
        list.push_back(name.get<std::string>());
    }
    out = std::move(list);
    return {};
}
Json ValueTraits<std::vector<std::string>>::write(const std::vector<std::string>& value) {
    return value;
}

std::string ValueTraits<NumbersByName>::read(const Json& json, const FieldRules& rules,
                                             NumbersByName& out) {
    if (!json.is_object()) return "must be an object of names and numbers";
    NumbersByName values;
    for (const auto& item : json.items()) {
        const std::string problem = read_number(item.value(), rules, values[item.key()]);
        if (!problem.empty()) return "\"" + item.key() + "\" " + problem;
    }
    out = std::move(values);
    return {};
}
Json ValueTraits<NumbersByName>::write(const NumbersByName& value) {
    Json json = Json::object();
    for (const auto& [name, number] : value) json[name] = number_to_json(number);
    return json;
}

std::string ValueTraits<NamesByName>::read(const Json& json, const FieldRules&, NamesByName& out) {
    if (!json.is_object()) return "must be an object of names and lists";
    NamesByName values;
    for (const auto& item : json.items()) {
        if (!item.value().is_array()) return "\"" + item.key() + "\" must be a list of strings";
        std::vector<std::string>& list = values[item.key()];
        for (const Json& name : item.value()) {
            if (!name.is_string()) return "\"" + item.key() + "\" must be a list of strings";
            list.push_back(name.get<std::string>());
        }
    }
    out = std::move(values);
    return {};
}
Json ValueTraits<NamesByName>::write(const NamesByName& value) {
    Json json = Json::object();
    for (const auto& [name, list] : value) json[name] = list;
    return json;
}

}  // namespace kiln
