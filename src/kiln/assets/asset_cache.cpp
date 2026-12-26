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

TexturedMaterial AssetCache::material(const std::string& path, Errors& errors) {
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
    TexturedMaterial material;
    if (!entry.value) return material;
    static_cast<Material&>(material) = *entry.value;
    const std::pair<TexturedMaterial::Slot, const std::string*> images[] = {
        {TexturedMaterial::kBaseColor, &material.base_color_texture},
        {TexturedMaterial::kMetallicRoughness, &material.metallic_roughness_texture},
        {TexturedMaterial::kNormal, &material.normal_texture},
        {TexturedMaterial::kEmissive, &material.emissive_texture}};
    for (const auto& [slot, image] : images) {
        if (!image->empty()) {
            material.textures[slot] =
                texture(*image, texture_use(slot, material.transparency), errors);
        }
    }
    return material;
}

template <typename T, typename Load>
std::shared_ptr<const T> AssetCache::shared(const std::string& path,
                                            Entry<std::shared_ptr<const T>>& entry, Load load,
                                            Errors& errors) {
    if (outdated(path, entry)) {
        const Result<std::shared_ptr<const T>> loaded = load(root_ / path);
        if (loaded.ok()) {
            entry.value = std::make_unique<std::shared_ptr<const T>>(loaded.value());
        } else {
            report({loaded.error()}, entry.value != nullptr, errors);
        }
    }
    return entry.value ? *entry.value : nullptr;
}

std::shared_ptr<const Texture> AssetCache::texture(const std::string& path, TextureUse use,
                                                   Errors& errors) {
    const auto load = [&](const std::filesystem::path& file) { return load_texture(file, use); };
    return shared(path, textures_[{path, use}], load, errors);
}

std::shared_ptr<const Clip> AssetCache::clip(const std::string& path, Errors& errors) {
    return shared(path, clips_[path], load_clip, errors);
}

std::shared_ptr<const Sky> AssetCache::sky(const std::string& path, bool separate_sun,
                                           Errors& errors) {
    const auto load = [&](const std::filesystem::path& file) {
        return load_sky(file, separate_sun);
    };
    return shared(path, skies_[{path, separate_sun}], load, errors);
}

const AssetCache::LoadedModel* AssetCache::model(const std::string& path, const std::string& rig,
                                                 Errors& errors) {
    Entry<LoadedModel>& entry = models_[{path, rig}];
    if (!rig.empty() && outdated(rig, rigs_[rig])) {
        Errors found;
        Rig loaded = load_rig(root_ / rig, found);
        report(found, rigs_[rig].value != nullptr, errors);
        if (found.empty()) rigs_[rig].value = std::make_unique<Rig>(std::move(loaded));
        // Every mesh with this rig must be loaded again.
        for (auto& [key, other] : models_) {
            if (key.second == rig) other.time = {};
        }
    }
    if (outdated(path, entry)) {
        Result<Model> loaded = load_model(root_ / path);
        if (!loaded.ok()) {
            report({loaded.error()}, entry.value != nullptr, errors);
        } else {
            if (!rig.empty() && rigs_[rig].value) apply_rig(loaded.value(), *rigs_[rig].value);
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
