#include "kiln/scene/view_keys.h"

#include <algorithm>
#include <map>
#include <set>

#include "kiln/core/input_names.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

// Every key that does something in the game, and one action that it is for.
std::map<std::string, std::string> keys_of_game(const ProjectSettings& settings) {
    std::map<std::string, std::string> used;
    for (const auto& [action, inputs] : settings.actions) {
        for (const std::string& input : inputs) {
            used.emplace(input.starts_with('-') ? input.substr(1) : input, action);
        }
    }
    return used;
}

}  // namespace

const std::vector<ViewKey>& standard_view_keys() {
    static const std::vector<ViewKey> keys = {
        {"help", "f1", "This list"},
        {"statistics", "f3", "Statistics"},
        {"free_camera", "f4", "Free camera"},
        {"shadows", "f5", "Shadows"},
        {"ambient_occlusion", "f6", "Ambient occlusion"},
        {"textures", "f7", "Textures"},
        {"wireframe", "f8", "Wireframe"},
        {"reflections", "f9", "Reflections"},
        {"bounced_light", "f10", "Bounced light"},
        {"fullscreen", "f11", "Full screen"},
    };
    return keys;
}

NamesByName view_keys(const ProjectSettings& settings) {
    std::map<std::string, std::string> taken = keys_of_game(settings);
    for (const auto& [name, keys] : settings.view_keys) {
        for (const std::string& key : keys) taken.emplace(key, name);
    }
    NamesByName found;
    for (const ViewKey& standard : standard_view_keys()) {
        const auto own = settings.view_keys.find(standard.name);
        if (own != settings.view_keys.end()) {
            found[standard.name] = own->second;
        } else if (!taken.contains(standard.key)) {
            found[standard.name] = {standard.key};
        }
    }
    return found;
}

void check_view_keys(const ProjectSettings& settings, const std::string& file, Errors& errors) {
    std::map<std::string, std::string> used = keys_of_game(settings);
    std::vector<std::string> names;
    for (const ViewKey& standard : standard_view_keys()) names.emplace_back(standard.name);
    for (const auto& [name, keys] : settings.view_keys) {
        const auto fail = [&](const std::string& message, const std::string& hint) {
            errors.push_back({"view_keys: " + message, hint, file});
        };
        if (std::find(names.begin(), names.end(), name) == names.end()) {
            fail("there is no \"" + name + "\"", suggest(name, names));
            continue;
        }
        for (const std::string& key : keys) {
            if (!is_key(key)) {
                fail("\"" + name + "\" uses \"" + key + "\", which does not exist",
                     suggest(key, key_names()));
                continue;
            }
            const auto [other, is_new] = used.emplace(key, name);
            if (is_new) continue;
            fail("\"" + name + "\" uses \"" + key + "\", which is also for \"" + other->second +
                     "\"",
                 "choose another key");
        }
    }
}

}  // namespace kiln
