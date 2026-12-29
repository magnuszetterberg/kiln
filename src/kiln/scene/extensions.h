#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/core/result.h"
#include "kiln/extension.h"
#include "kiln/scene/components.h"
#include "kiln/scene/struct_type.h"

namespace kiln {

inline constexpr const char* kExtensionSuffix = ".extension.json";

// The paths of .extension.json files, in the order of project.json, with their settings.
using ExtensionList = std::vector<std::pair<std::string, Json>>;

template <>
struct ValueTraits<ExtensionList> {
    static constexpr const char* kName = "{path: {setting: value}}";
    static std::string read(const Json& json, const FieldRules& rules, ExtensionList& out);
    static Json write(const ExtensionList& value);
};

// Says which library belongs to which platform. Paths are relative to the file itself, so that the
// folder of an extension can be copied into any project.
struct ExtensionFile {
    std::string linux_x64;
    std::string windows_x64;
    std::string macos;
};
const StructType& extension_file_type();

// The library of an extension for a platform, relative to the project.
Result<std::string> extension_library(const std::filesystem::path& root, const std::string& path,
                                      const std::string& platform);

// The fields of a component or of the settings, in the order they are described.
using FieldValues = std::vector<Json>;

// What an extension has told about itself.
struct Extension {
    struct Function {
        std::string name;
        std::string usage;
        std::string doc;
        kiln_function run = nullptr;
    };
    struct Event {
        std::string name;
        std::string usage;
        std::string doc;
    };
    struct Step {
        int32_t place = 0;
        kiln_step run = nullptr;
    };

    std::string name;
    std::string version;
    std::string doc;
    kiln_description calls{};
    StructType settings;
    FieldValues setting_values;
    std::vector<ComponentType> components;
    std::vector<Function> functions;
    std::vector<Event> events;
    std::vector<Step> steps;
    bool uses_physics = false;
};

// The extensions of one project. Does not run anything of them yet, see RunningExtensions.
class Extensions {
public:
    using Main = void (*)(kiln_setup* setup, kiln_get get);
    struct Source {
        Main main = nullptr;
        std::string file;                // for messages
        const Json* settings = nullptr;  // in the document
    };

    // Loads the libraries that project.json lists.
    static std::shared_ptr<const Extensions> load(const std::filesystem::path& root,
                                                  const JsonDocument& project, Errors& errors);
    static std::shared_ptr<const Extensions> create(const std::vector<Source>& sources,
                                                    const JsonDocument& project, Errors& errors);

    const std::vector<Extension>& all() const { return extensions_; }
    // Those of Kiln itself, followed by those of the extensions.
    const ComponentTypes& component_types() const { return types_; }
    Json schema() const;

private:
    std::vector<Extension> extensions_;
    ComponentTypes types_;
};

// Names that extensions cannot have, because scripts already use them for something else.
const std::vector<std::string>& reserved_names();

}  // namespace kiln
