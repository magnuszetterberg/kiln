#include "kiln/assets/asset_cache.h"

#include <utility>

#include "kiln/core/text.h"

namespace kiln {

template <typename T>
bool AssetCache::outdated(const std::string& path, Entry<T>& entry) const {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(root_ / path, error);
    // Editors often replace a file, so it can be gone for a moment.
    if (error && entry.value) return false;
    if (entry.value && time == entry.time) return false;
    entry.time = time;
    return true;
}

void AssetCache::report(const Errors& found, bool has_working_version, Errors& errors) {
    if (!has_working_version) {
        errors.insert(errors.end(), found.begin(), found.end());
        return;
    }
    for (const Error& error : found) messages_.push_back("not reloaded: " + to_string(error));
}

Material AssetCache::material(const std::string& path, Errors& errors) {
    Entry<Material>& entry = materials_[path];
    if (outdated(path, entry)) {
        Errors found;
        const Material loaded = load_material(root_ / path, found);
        if (found.empty()) {
            entry.value = std::make_unique<Material>(loaded);
        } else {
            report(found, entry.value != nullptr, errors);
        }
    }
    return entry.value ? *entry.value : Material{};
}

const AssetCache::LoadedModel* AssetCache::model(const std::string& path, Errors& errors) {
    Entry<LoadedModel>& entry = models_[path];
    if (outdated(path, entry)) {
        Result<Model> loaded = load_model(root_ / path);
        if (!loaded.ok()) {
            report({loaded.error()}, entry.value != nullptr, errors);
        } else {
            entry.value = std::make_unique<LoadedModel>(LoadedModel{std::move(loaded.value()), 0});
            meshes_.clear();
            for (auto& [name, other] : models_) {
                if (!other.value) continue;
                other.value->first_mesh = static_cast<uint32_t>(meshes_.size());
                for (const Model::Part& part : other.value->model.parts) {
                    meshes_.push_back(part.geometry);
                }
            }
        }
    }
    return entry.value.get();
}

std::vector<std::string> AssetCache::take_messages() {
    return std::exchange(messages_, {});
}

}  // namespace kiln
