#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/sim/simulation.h"

namespace kiln {

// Brings changes of scene, prefab, and script files into a running game. Meshes, materials, and
// other assets are reloaded by the AssetCache.
class LiveReload {
public:
    LiveReload(std::filesystem::path root, Simulation& simulation);

    // Looks for changed files. Only what is different in a file is changed in the game, so that
    // things stay where they have moved. Returns what happened, also if a file has mistakes. In
    // that case the game goes on without the change.
    std::vector<std::string> update();

private:
    using Files = std::map<std::string, std::filesystem::file_time_type>;
    // Everything a scene file says about an entity, with prefabs filled in.
    struct Description {
        std::string parent;
        Json components;
    };
    using Descriptions = std::map<std::string, Description>;

    Files files(std::string_view suffix) const;
    Descriptions describe_scene(Errors& errors) const;
    void apply(const Descriptions& wanted, Errors& errors);
    void change(Entity entity, const Json& before, const Json& after, const std::string& name,
                Errors& errors);

    std::filesystem::path root_;
    Simulation& simulation_;
    std::string scene_;
    Files scripts_;
    Files scenes_;
    Descriptions known_;
};

}  // namespace kiln
