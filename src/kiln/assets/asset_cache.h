#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "kiln/assets/clip.h"
#include "kiln/assets/model.h"
#include "kiln/assets/sky.h"
#include "kiln/core/result.h"

namespace kiln {

// Keeps the materials, images, models, sounds, and skies of a project in memory, and loads a file
// again when it changes.
class AssetCache {
public:
    struct LoadedModel {
        Model model;
        uint32_t first_mesh = 0;  // place of the first part in meshes()
    };

    // For games that run in real time. Asking for the time of every file in every frame takes
    // milliseconds, above all on Windows.
    static constexpr std::chrono::milliseconds kRealTime{500};

    // Looks at most this often whether a file has changed. By default, it does whenever something
    // asks for the file.
    explicit AssetCache(std::filesystem::path root,
                        std::chrono::milliseconds check_every = std::chrono::milliseconds(0))
        : root_(std::move(root)), check_every_(check_every) {}

    // Paths are relative to the project. A file that breaks while the game runs keeps its last
    // working version, and the problem goes to take_messages.
    TexturedMaterial material(const std::string& path, Errors& errors);
    // A plain material with only this image.
    TexturedMaterial image(const std::string& path, Errors& errors);
    // Null if the file cannot be loaded. Valid until the next call with the same path.
    // With a rig, the mesh gets that skeleton, and the path of the rig belongs to the path.
    const LoadedModel* model(const std::string& path, const std::string& rig, Errors& errors);

    // Null if the file cannot be loaded. Relative to the entity.
    std::shared_ptr<const std::vector<glm::mat4>> copies(const std::string& path, Errors& errors);

    // Null if the file cannot be loaded.
    std::shared_ptr<const Clip> clip(const std::string& path, Errors& errors);

    // Null if the file cannot be loaded.
    std::shared_ptr<const Sky> sky(const std::string& path, bool separate_sun, Errors& errors);

    // Null if the file cannot be loaded.
    std::shared_ptr<const CustomShader> shader(const std::string& path, Errors& errors);

    // The parts of every loaded model. Only changes when a model is loaded.
    const std::vector<std::shared_ptr<const Geometry>>& meshes() const { return meshes_; }

    std::vector<std::string> take_messages();

private:
    template <typename T>
    struct Entry {
        std::unique_ptr<T> value;
        std::filesystem::file_time_type time;
        std::chrono::steady_clock::time_point checked;
    };

    // Returns true if the file must be loaded, because it is new or has changed.
    template <typename T>
    bool outdated(const std::string& path, Entry<T>& entry) const;
    std::shared_ptr<const Texture> texture(const std::string& path, TextureUse use, Errors& errors);
    // Loads the file if needed, and returns the newest version that worked, or null.
    template <typename T, typename Load>
    std::shared_ptr<const T> shared(const std::string& path, Entry<std::shared_ptr<const T>>& entry,
                                    Load load, Errors& errors);
    void report(const Errors& found, bool has_working_version, Errors& errors);

    std::filesystem::path root_;
    std::chrono::milliseconds check_every_;
    std::map<std::string, Entry<Material>> materials_;
    std::map<std::pair<std::string, TextureUse>, Entry<std::shared_ptr<const Texture>>> textures_;
    std::map<std::pair<std::string, std::string>, Entry<LoadedModel>> models_;  // and their rig
    std::map<std::string, Entry<Rig>> rigs_;
    std::map<std::string, Entry<std::shared_ptr<const std::vector<glm::mat4>>>> copies_;
    std::map<std::string, Entry<std::shared_ptr<const Clip>>> clips_;
    std::map<std::pair<std::string, bool>, Entry<std::shared_ptr<const Sky>>> skies_;
    std::map<std::string, Entry<std::shared_ptr<const CustomShader>>> shaders_;
    std::vector<std::shared_ptr<const Geometry>> meshes_;
    std::vector<std::string> messages_;
};

}  // namespace kiln
