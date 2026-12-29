#include "kiln/scene/extensions.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "kiln/core/text.h"
#include "kiln/platform/dynamic_library.h"
#include "kiln/scene/project.h"
#include "kiln/scene/running_extensions.h"

// Collects what an extension tells about itself.
struct kiln_setup {
    kiln::Extension extension;
    std::vector<std::string> problems;
    std::vector<std::string> missing_groups;
    bool described = false;
};

namespace kiln {
namespace {

namespace fs = std::filesystem;

// Starts with the default values, which a type does not know.
class FieldStorage final : public ComponentStorageBase {
public:
    explicit FieldStorage(FieldValues initial) : initial_(std::move(initial)) {}

    void* add(uint32_t entity) override {
        if (void* existing = items_.get(entity)) return existing;
        auto* values = static_cast<FieldValues*>(items_.add(entity));
        *values = initial_;
        return values;
    }
    void* get(uint32_t entity) override { return items_.get(entity); }
    void remove(uint32_t entity) override { items_.remove(entity); }
    const std::vector<uint32_t>& owners() const override { return items_.owners(); }

private:
    FieldValues initial_;
    ComponentStorage<FieldValues> items_;
};

std::string text_of(const char* text) {
    return text != nullptr ? clean_utf8(text) : std::string();
}

bool is_name(const std::string& name) {
    return !name.empty() && name[0] >= 'a' && name[0] <= 'z' &&
           std::all_of(name.begin(), name.end(), [](char letter) {
               return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') ||
                      letter == '_';
           });
}

// Whether something belongs to an extension by its name, so that no two of them clash.
bool belongs_to(const std::string& name, const std::string& extension) {
    return is_name(name) && (name == extension || name.starts_with(extension + "_"));
}

template <typename T>
void add_conversion(Field& field, size_t index) {
    field.type = ValueTraits<T>::kName;
    field.read = [index, rules = field.rules](void* object, const Json& json) {
        T value{};
        std::string problem = ValueTraits<T>::read(json, rules, value);
        if (problem.empty()) {
            (*static_cast<FieldValues*>(object))[index] = ValueTraits<T>::write(value);
        }
        return problem;
    };
    field.default_value = ValueTraits<T>::write(T{});
}

void add_choice(Field& field, size_t index) {
    field.type = "choice";
    field.read = [index, options = field.options](void* object, const Json& json) -> std::string {
        std::string list;
        for (const std::string& option : options) {
            if (json == option) {
                (*static_cast<FieldValues*>(object))[index] = json;
                return {};
            }
            list += (list.empty() ? "" : ", ") + option;
        }
        return "must be one of: " + list;
    };
    field.default_value = field.options.empty() ? "" : field.options[0];
}

// Adds a field, and its default to the values.
void add_field(kiln_setup& setup, const std::string& owner, const kiln_field* source,
               StructType& type, FieldValues& values) {
    if (source == nullptr) {
        setup.problems.push_back(owner + " has a field that is null");
        return;
    }
    Field field;
    field.name = text_of(source->name);
    field.doc = text_of(source->doc);
    const std::string name = owner + "." + field.name;
    if (!is_name(field.name)) {
        setup.problems.push_back(name +
                                 " needs a name with small letters, digits, and _, starting with "
                                 "a letter");
    }
    if (type.find(field.name) != nullptr) setup.problems.push_back(name + " is there twice");
    if (field.doc.empty()) setup.problems.push_back(name + " needs a doc");
    if (source->min != 0.0 || source->max != 0.0) {
        if (std::isfinite(source->min)) field.rules.min = static_cast<float>(source->min);
        if (std::isfinite(source->max)) field.rules.max = static_cast<float>(source->max);
    }
    for (uint32_t i = 0; source->options != nullptr && i < source->option_count; ++i) {
        field.options.push_back(text_of(source->options[i]));
    }

    const size_t index = values.size();
    switch (source->type) {
        case KILN_FIELD_TRUTH:
            add_conversion<bool>(field, index);
            break;
        case KILN_FIELD_NUMBER:
            add_conversion<float>(field, index);
            break;
        case KILN_FIELD_WHOLE:
            add_conversion<int>(field, index);
            break;
        case KILN_FIELD_VECTOR:
            add_conversion<glm::vec3>(field, index);
            break;
        case KILN_FIELD_TEXT:
            add_conversion<std::string>(field, index);
            break;
        case KILN_FIELD_CHOICE:
            add_choice(field, index);
            if (field.options.empty()) setup.problems.push_back(name + " needs options");
            break;
        default:
            setup.problems.push_back(name + " has the type " + std::to_string(source->type) +
                                     ", which does not exist");
            return;
    }
    field.write = [index](const void* object) {
        return (*static_cast<const FieldValues*>(object))[index];
    };

    values.push_back(field.default_value);
    ValueStore store;
    kiln_value initial{};
    Json json = field.default_value;
    std::string problem = store.copy(source->initial, initial);
    if (problem.empty() && initial.type != KILN_NOTHING) problem = value_to_json(initial, json);
    if (problem.empty()) problem = field.read(&values, json);
    if (!problem.empty()) setup.problems.push_back(name + ": its initial value " + problem);
    field.default_value = values[index];
    type.fields.push_back(std::move(field));
}

// The functions for kiln_extension_main.

void setup_describe(kiln_setup* setup, const kiln_description* description) {
    if (description == nullptr) return;
    setup->described = true;
    Extension& extension = setup->extension;
    extension.name = text_of(description->name);
    extension.version = text_of(description->version);
    extension.doc = text_of(description->doc);
    extension.calls = *description;
    // These may be gone soon.
    extension.calls.name = extension.calls.version = extension.calls.doc = nullptr;
}

void setup_add_component(kiln_setup* setup, const kiln_component* component) {
    if (component == nullptr) return;
    StructType layout{text_of(component->name), text_of(component->doc), {}};
    FieldValues initial;
    for (uint32_t i = 0; component->fields != nullptr && i < component->field_count; ++i) {
        add_field(*setup, layout.name, &component->fields[i], layout, initial);
    }
    // The storage of its default values lives as long as the type, so its address is a good id.
    const auto kept = std::make_shared<const FieldValues>(std::move(initial));
    setup->extension.components.push_back(
        {std::move(layout), kept.get(), [kept] { return std::make_unique<FieldStorage>(*kept); }});
}

void setup_add_setting(kiln_setup* setup, const kiln_field* field) {
    add_field(*setup, "settings", field, setup->extension.settings,
              setup->extension.setting_values);
}

void setup_add_function(kiln_setup* setup, const char* name, const char* usage, const char* doc,
                        kiln_function function) {
    setup->extension.functions.push_back({text_of(name), text_of(usage), text_of(doc), function});
}

void setup_add_event(kiln_setup* setup, const char* name, const char* usage, const char* doc) {
    setup->extension.events.push_back({text_of(name), text_of(usage), text_of(doc)});
}

void setup_add_step(kiln_setup* setup, int32_t place, kiln_step step) {
    if (place < KILN_START_OF_TICK || place > KILN_AFTER_PHYSICS) {
        setup->problems.push_back("there is no place " + std::to_string(place) + " for a step");
    } else if (step == nullptr) {
        setup->problems.push_back("a step is null");
    } else {
        setup->extension.steps.push_back({place, step});
    }
}

const void* get_group(kiln_setup* setup, const char* group) {
    static const kiln_core core = [] {
        kiln_core calls{};
        calls.describe = setup_describe;
        calls.add_component = setup_add_component;
        calls.add_setting = setup_add_setting;
        calls.add_function = setup_add_function;
        calls.add_event = setup_add_event;
        calls.add_step = setup_add_step;
        add_running_calls(calls);
        return calls;
    }();
    const std::string name = text_of(group);
    if (name == KILN_CORE) return &core;
    if (name == KILN_POSE) return &pose_calls();
    if (name == KILN_ANIMATION) return &animation_calls();
    if (name == KILN_MESH) return &mesh_calls();
    if (name == KILN_AUDIO) return &audio_calls();
    if (name == KILN_PHYSICS) {
        setup->extension.uses_physics = true;
        return &physics_calls();
    }
    setup->missing_groups.push_back(name);
    return nullptr;
}

// Everything that can only be checked once an extension is fully described.
void check(kiln_setup& setup) {
    const Extension& extension = setup.extension;
    std::vector<std::string>& problems = setup.problems;
    if (!is_name(extension.name)) {
        problems.push_back("the name \"" + extension.name +
                           "\" must have small letters, digits, and _, starting with a letter");
    }
    const std::vector<std::string>& reserved = reserved_names();
    if (std::find(reserved.begin(), reserved.end(), extension.name) != reserved.end()) {
        problems.push_back("the name \"" + extension.name +
                           "\" already means something else in scripts");
    }
    if (extension.doc.empty()) problems.push_back("it needs a doc");
    const std::string rule =
        " must be called \"" + extension.name + "\", or \"" + extension.name + "_\" and more";
    std::set<std::string> names;
    for (const ComponentType& type : extension.components) {
        const std::string& name = type.layout.name;
        if (!belongs_to(name, extension.name)) {
            problems.push_back("the component \"" + name + "\"" + rule);
        }
        if (find_component_type(name) != nullptr || !names.insert(name).second) {
            problems.push_back("there already is a component \"" + name + "\"");
        }
        if (type.layout.doc.empty()) {
            problems.push_back("the component \"" + name + "\" needs a doc");
        }
    }
    names.clear();
    for (const Extension::Event& event : extension.events) {
        if (!belongs_to(event.name, extension.name)) {
            problems.push_back("the event \"" + event.name + "\"" + rule);
        }
        if (!names.insert(event.name).second) {
            problems.push_back("there already is an event \"" + event.name + "\"");
        }
        if (event.doc.empty()) problems.push_back("the event \"" + event.name + "\" needs a doc");
    }
    names.clear();
    for (const Extension::Function& function : extension.functions) {
        const std::string name = "the function \"" + function.name + "\"";
        if (!is_name(function.name)) {
            problems.push_back(name + " needs a name with small letters, digits, and _");
        }
        if (!names.insert(function.name).second) problems.push_back(name + " is there twice");
        if (function.usage.empty() || function.doc.empty()) {
            problems.push_back(name + " needs a usage and a doc");
        }
        if (function.run == nullptr) problems.push_back(name + " is null");
    }
}

}  // namespace

const std::vector<std::string>& reserved_names() {
    static const std::vector<std::string> names = {
        // Tables, functions, and values that every script has.
        "assert", "audio", "coroutine", "debug", "entity", "error", "getmetatable", "input", "io",
        "ipairs", "log", "math", "next", "os", "package", "pairs", "pcall", "physics", "print",
        "rawequal", "rawget", "rawlen", "rawset", "require", "ros", "saved", "select",
        "setmetatable", "shared", "string", "table", "time", "tonumber", "tostring", "type", "utf8",
        "vec3", "warn", "water", "world", "xpcall",
        // Functions of tests.
        "click", "expect", "move_mouse", "press", "release", "set_axis", "step", "tap", "type_text",
        // What an entity has besides its components.
        "add", "alive", "angular_velocity", "animate", "animation_time", "bone_position", "call",
        "child", "destroy", "emit", "forward", "joint_state", "look_at", "name", "parent", "prefab",
        "push", "remove", "right", "set_angular_velocity", "set_velocity", "spin", "to_local",
        "to_world", "up", "vehicle_state", "velocity", "world_position",
        // The beginnings of Kiln's own events.
        "animation", "change", "collision", "submit",
        // Words of Lua.
        "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "global", "goto",
        "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until",
        "while"};
    return names;
}

std::string ValueTraits<ExtensionList>::read(const Json& json, const FieldRules&,
                                             ExtensionList& out) {
    if (!json.is_object()) return "must be an object of paths and settings";
    ExtensionList list;
    for (const auto& item : json.items()) {
        if (!item.value().is_object())
            return "\"" + item.key() + "\" must be an object, such as {}";
        list.emplace_back(item.key(), item.value());
    }
    out = std::move(list);
    return {};
}

Json ValueTraits<ExtensionList>::write(const ExtensionList& value) {
    Json json = Json::object();
    for (const auto& [path, settings] : value) json[path] = settings;
    return json;
}

const StructType& extension_file_type() {
    static const StructType type =
        StructBuilder<ExtensionFile>("extension",
                                     "Where the libraries of an extension are, stored in a "
                                     ".extension.json file. Paths start in the folder of this file")
            .field(&ExtensionFile::linux_x64, "linux_x64", "Library for Linux, such as libface.so")
            .field(&ExtensionFile::windows_x64, "windows_x64",
                   "Library for Windows, such as face.dll")
            .field(&ExtensionFile::macos, "macos", "Library for macOS, such as libface.dylib")
            .build();
    return type;
}

Result<std::string> extension_library(const fs::path& root, const std::string& path,
                                      const std::string& platform) {
    const std::string file = (root / path).generic_string();
    const Result<JsonDocument> document = load_json(root / path);
    if (!document.ok()) return document.error();
    ExtensionFile paths;
    Errors errors;
    read_struct(extension_file_type(), &paths, document.value().root, document.value(), errors);
    if (!errors.empty()) return errors.front();
    const Field* field = extension_file_type().find(platform);
    const std::string library =
        field != nullptr ? field->write(&paths).get<std::string>() : std::string();
    if (library.empty()) {
        return Error{"this extension has no library for " + platform,
                     "build it for this platform, and add the path here as \"" + platform + "\"",
                     file};
    }
    const std::string inside =
        (fs::path(path).parent_path() / library).lexically_normal().generic_string();
    if (inside.starts_with("..") || fs::path(inside).is_absolute()) {
        return Error{"the library \"" + library + "\" is outside of the project",
                     "copy it into the folder of the extension", file};
    }
    if (!fs::is_regular_file(root / inside)) {
        return Error{"the library \"" + library + "\" does not exist",
                     "build the extension, or correct the path, which starts in the folder of this "
                     "file",
                     file, document.value().line_of(document.value().root[platform])};
    }
    return inside;
}

std::shared_ptr<const Extensions> Extensions::load(const fs::path& root,
                                                   const JsonDocument& project, Errors& errors) {
    std::vector<Source> sources;
    for (const auto& item : project.root["extensions"].items()) {
        const std::string& path = item.key();
        if (!path.ends_with(kExtensionSuffix) || !fs::is_regular_file(root / path)) {
            errors.push_back(
                project.error(item.value(), "there is no extension \"" + path + "\"",
                              suggest(path, files_with_suffix(root, kExtensionSuffix))));
            continue;
        }
        const Result<std::string> library = extension_library(root, path, extension_platform());
        if (!library.ok()) {
            errors.push_back(library.error());
            continue;
        }
        const Result<void*> main = load_function(root / library.value(), "kiln_extension_main");
        if (!main.ok()) {
            errors.push_back(main.error());
            continue;
        }
        sources.push_back(
            {reinterpret_cast<Main>(main.value()), (root / path).generic_string(), &item.value()});
    }
    return create(sources, project, errors);
}

std::shared_ptr<const Extensions> Extensions::create(const std::vector<Source>& sources,
                                                     const JsonDocument& project, Errors& errors) {
    auto result = std::make_shared<Extensions>();
    auto types = std::make_shared<std::vector<ComponentType>>(*builtin_component_types());
    std::map<std::string, std::string> files;
    for (const Source& source : sources) {
        kiln_setup setup;
        source.main(&setup, get_group);
        if (!setup.described) {
            std::string groups;
            for (const std::string& group : setup.missing_groups) {
                groups += (groups.empty() ? "" : ", ") + group;
            }
            errors.push_back(
                groups.empty()
                    ? Error{"this extension did not describe itself",
                            "call describe() in kiln_extension_main", source.file}
                    : Error{"this extension was built for another version of Kiln. It needs " +
                                groups +
                                ", and this Kiln has " KILN_CORE ", " KILN_POSE ", " KILN_ANIMATION
                                ", " KILN_MESH ", " KILN_AUDIO ", and " KILN_PHYSICS,
                            "build it again with the extension.h of this Kiln, or use another "
                            "version of the extension",
                            source.file});
            continue;
        }
        check(setup);
        Extension& extension = setup.extension;
        const auto [other, added] = files.emplace(extension.name, source.file);
        if (!added) setup.problems.push_back("it has the same name as " + other->second);
        for (const std::string& problem : setup.problems) {
            errors.push_back({"in the extension \"" + extension.name + "\", " + problem,
                              "change the extension", source.file});
        }
        // Would only lead to more messages about the same.
        if (!setup.problems.empty()) continue;
        extension.settings.name = extension.name;
        if (source.settings != nullptr) {
            read_struct(extension.settings, &extension.setting_values, *source.settings, project,
                        errors);
        }
        types->insert(types->end(), extension.components.begin(), extension.components.end());
        result->extensions_.push_back(std::move(extension));
    }
    result->types_ = std::move(types);
    return result;
}

Json Extensions::schema() const {
    Json all = Json::object();
    for (const Extension& extension : extensions_) {
        Json json = {{"doc", extension.doc}, {"version", extension.version}};
        json["settings"] = struct_schema(extension.settings)["fields"];
        for (const char* part : {"components", "functions", "events"}) json[part] = Json::object();
        for (const ComponentType& type : extension.components) {
            json["components"][type.layout.name] = struct_schema(type.layout);
        }
        for (const Extension::Function& function : extension.functions) {
            json["functions"][function.usage] = function.doc;
        }
        for (const Extension::Event& event : extension.events) {
            json["events"]["on_" + event.name + "(" + event.usage + ")"] = event.doc;
        }
        all[extension.name] = std::move(json);
    }
    return all;
}

}  // namespace kiln
