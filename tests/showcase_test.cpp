// The showcase must use everything that games can use, so that nothing breaks unnoticed. Its own
// tests play it. This one finds what it leaves out.

#include <doctest/doctest.h>

#include <filesystem>
#include <map>
#include <set>
#include <string>

#include "kiln/core/json.h"
#include "kiln/core/text.h"
#include "kiln/scene/components.h"
#include "kiln/scene/project.h"
#include "kiln/scene/struct_type.h"
#include "kiln/sim/scripts.h"

namespace {

const std::filesystem::path kShowcase = std::filesystem::path(KILN_TEST_GAMES) / "showcase";

// The values of all fields that have one of a few names as their value, by "struct.field".
using Choices = std::map<std::string, std::set<std::string>>;

void add_choices(const std::string& name, const kiln::Json& schema, Choices& choices) {
    for (const auto& [field, description] : schema["fields"].items()) {
        if (!description.contains("options")) continue;
        for (const kiln::Json& option : description["options"]) {
            choices[name + "." + field].insert(option.get<std::string>());
        }
    }
}

// Takes away what this object uses. Leaving out a field uses its default.
void use_choices(const std::string& name, const kiln::Json& schema, const kiln::Json& object,
                 Choices& left) {
    for (const auto& [field, description] : schema["fields"].items()) {
        if (!description.contains("options")) continue;
        left[name + "." + field].erase(object.value(field, description["default"]));
    }
}

std::string read(const std::filesystem::path& path) {
    return kiln::read_file(path).value();
}

}  // namespace

TEST_CASE("the showcase uses every component, and every choice in components and materials") {
    std::set<std::string> components;
    Choices choices;
    for (const kiln::ComponentType& type : kiln::component_types()) {
        components.insert(type.layout.name);
        add_choices(type.layout.name, kiln::struct_schema(type.layout), choices);
    }
    const kiln::Json material = kiln::struct_schema(kiln::material_type());
    add_choices("material", material, choices);
    for (const auto& entry : std::filesystem::recursive_directory_iterator(kShowcase)) {
        const std::string name = entry.path().filename().string();
        if (name.ends_with(".material.json")) {
            use_choices("material", material, kiln::Json::parse(read(entry.path())), choices);
        }
        if (!name.ends_with(".scene.json") && !name.ends_with(".prefab.json")) continue;
        const kiln::Json scene = kiln::Json::parse(read(entry.path()));
        for (const kiln::Json& entity : scene["entities"]) {
            for (const kiln::ComponentType& type : kiln::component_types()) {
                const auto component = entity.find(type.layout.name);
                if (component == entity.end()) continue;
                components.erase(type.layout.name);
                use_choices(type.layout.name, kiln::struct_schema(type.layout), *component,
                            choices);
            }
        }
    }
    for (const std::string& name : components) FAIL_CHECK("no entity has the component " << name);
    for (const auto& [field, values] : choices) {
        // It shows what they are for, not every corner of the screen.
        if (field == "ui.anchor" || field == "text.align") continue;
        for (const std::string& value : values) FAIL_CHECK("nothing has " << field << " " << value);
    }
}

TEST_CASE("the showcase calls every script function") {
    std::string scripts;
    for (const auto& entry : std::filesystem::directory_iterator(kShowcase / "scripts")) {
        scripts += read(entry.path());
    }
    const kiln::Json schema = kiln::scripting_schema();
    const auto check = [&](const kiln::Json& functions, const std::string& before) {
        for (const auto& [usage, doc] : functions.items()) {
            std::string name = usage.substr(0, usage.find('('));
            // Methods are called on something with any name.
            if (name.starts_with("entity:")) name = name.substr(6);
            if (scripts.find(before + name + "(") == std::string::npos) {
                FAIL_CHECK("no script has " << before << name);
            }
        }
    };
    check(schema["functions"], "");
    check(schema["callbacks"], "function ");
}
