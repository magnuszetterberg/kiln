#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "kiln/assets/clip.h"
#include "kiln/assets/model.h"
#include "kiln/core/result.h"

namespace kiln {

// Keeps the materials, images, models, and sounds of a project in memory, and loads a file again
// when it changes.
class AssetCache {
public:
    struct LoadedModel {
        Model model;
        uint32_t first_mesh = 0;  // place of the first part in meshes()
    };

    explicit AssetCache(std::filesystem::path root) : root_(std::move(root)) {}

    // Paths are relative to the project. A file that breaks while the game runs keeps its last
    // working version, and the problem goes to take_messages.
    TexturedMaterial material(const std::string& path, Errors& errors);
    // Null if the file cannot be loaded. Valid until the next call with the same path.
    const LoadedModel* model(const std::string& path, Errors& errors);

    // Null if the file cannot be loaded.
    std::shared_ptr<const Clip> clip(const std::string& path, Errors& errors);

    // The parts of every loaded model. Only changes when a model is loaded.
    const std::vector<std::shared_ptr<const Geometry>>& meshes() const { return meshes_; }

    std::vector<std::string> take_messages();

private:
    template <typename T>
    struct Entry {
        std::unique_ptr<T> value;
        std::filesystem::file_time_type time;
    };

    // Returns true if the file must be loaded, because it is new or has changed.
    template <typename T>
    bool outdated(const std::string& path, Entry<T>& entry) const;
    std::shared_ptr<const Texture> texture(const std::string& path, TextureUse use, Errors& errors);
    void report(const Errors& found, bool has_working_version, Errors& errors);

    std::filesystem::path root_;
    std::map<std::string, Entry<Material>> materials_;
    std::map<std::pair<std::string, TextureUse>, Entry<std::shared_ptr<const Texture>>> textures_;
    std::map<std::string, Entry<LoadedModel>> models_;
    std::map<std::string, Entry<std::shared_ptr<const Clip>>> clips_;
    std::vector<std::shared_ptr<const Geometry>> meshes_;
    std::vector<std::string> messages_;
};

}  // namespace kiln
