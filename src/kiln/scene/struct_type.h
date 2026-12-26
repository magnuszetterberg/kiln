#pragma once

#include <functional>
#include <glm/glm.hpp>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kiln/core/json.h"

namespace kiln {

struct FieldRules {
    std::optional<float> min = {};
    std::optional<float> max = {};
    bool required = false;
};

// Describes one field of a struct. Parsing, saving, validation, and the schema all come from this.
struct Field {
    std::string name;
    std::string type;
    std::string doc;
    FieldRules rules;
    std::vector<std::string> options;
    Json default_value;
    // Returns what is wrong with the value, or an empty string.
    std::function<std::string(void* object, const Json& value)> read;
    std::function<Json(const void* object)> write;
};

struct StructType {
    std::string name;
    std::string doc;
    std::vector<Field> fields;

    const Field* find(const std::string& field) const;
    std::vector<std::string> field_names() const;
};

// Reads every field present in json and adds a problem to errors for each invalid one.
// With may_be_partial, missing required fields are fine.
void read_struct(const StructType& type, void* object, const Json& json,
                 const JsonDocument& document, Errors& errors, bool may_be_partial = false);

// Writes the fields that differ from their defaults, in declaration order.
Json write_struct(const StructType& type, const void* object);

Json struct_schema(const StructType& type);

using NumbersByName = std::map<std::string, float>;
using NamesByName = std::map<std::string, std::vector<std::string>>;

// Conversions between C++ values and JSON. read returns a problem or an empty string.
template <typename T>
struct ValueTraits;

#define KILN_DECLARE_VALUE(Type, Name)                                                 \
    template <>                                                                        \
    struct ValueTraits<Type> {                                                         \
        static constexpr const char* kName = Name;                                     \
        static std::string read(const Json& json, const FieldRules& rules, Type& out); \
        static Json write(const Type& value);                                          \
    }
KILN_DECLARE_VALUE(bool, "bool");
KILN_DECLARE_VALUE(int, "int");
KILN_DECLARE_VALUE(float, "number");
KILN_DECLARE_VALUE(glm::vec3, "[x, y, z]");
KILN_DECLARE_VALUE(std::string, "string");
KILN_DECLARE_VALUE(std::vector<std::string>, "[string]");
KILN_DECLARE_VALUE(NumbersByName, "{name: number}");
KILN_DECLARE_VALUE(NamesByName, "{name: [string]}");
#undef KILN_DECLARE_VALUE

template <typename Struct>
class StructBuilder {
public:
    StructBuilder(std::string name, std::string doc) : type_{std::move(name), std::move(doc), {}} {}

    template <typename T>
    StructBuilder& field(T Struct::*member, std::string name, std::string doc,
                         FieldRules rules = {}) {
        Field field;
        field.name = std::move(name);
        field.type = ValueTraits<T>::kName;
        field.doc = std::move(doc);
        field.rules = rules;
        field.read = [member, rules](void* object, const Json& json) {
            return ValueTraits<T>::read(json, rules, static_cast<Struct*>(object)->*member);
        };
        field.write = [member](const void* object) {
            return ValueTraits<T>::write(static_cast<const Struct*>(object)->*member);
        };
        return add(std::move(field));
    }

    // A field of a struct inside the struct.
    template <typename Inner, typename T>
    StructBuilder& field(Inner Struct::*outer, T Inner::*member, std::string name, std::string doc,
                         FieldRules rules = {}) {
        Field field;
        field.name = std::move(name);
        field.type = ValueTraits<T>::kName;
        field.doc = std::move(doc);
        field.rules = rules;
        field.read = [outer, member, rules](void* object, const Json& json) {
            return ValueTraits<T>::read(json, rules, static_cast<Struct*>(object)->*outer.*member);
        };
        field.write = [outer, member](const void* object) {
            return ValueTraits<T>::write(static_cast<const Struct*>(object)->*outer.*member);
        };
        return add(std::move(field));
    }

    // An enum stored as one of the given names, in the order of the enum's values.
    template <typename Enum>
    StructBuilder& choice(Enum Struct::*member, std::string name, std::vector<std::string> options,
                          std::string doc) {
        Field field;
        field.name = std::move(name);
        field.type = "choice";
        field.doc = std::move(doc);
        field.options = options;
        field.read = [member, options](void* object, const Json& json) -> std::string {
            for (size_t i = 0; i < options.size(); ++i) {
                if (json.is_string() && json.get_ref<const std::string&>() == options[i]) {
                    static_cast<Struct*>(object)->*member = static_cast<Enum>(i);
                    return {};
                }
            }
            std::string list;
            for (const std::string& option : options) list += (list.empty() ? "" : ", ") + option;
            return "must be one of: " + list;
        };
        field.write = [member, options](const void* object) {
            return Json(options[static_cast<size_t>(static_cast<const Struct*>(object)->*member)]);
        };
        return add(std::move(field));
    }

    StructType build() { return std::move(type_); }

private:
    StructBuilder& add(Field field) {
        const Struct defaults{};
        field.default_value = field.write(&defaults);
        type_.fields.push_back(std::move(field));
        return *this;
    }

    StructType type_;
};

}  // namespace kiln
