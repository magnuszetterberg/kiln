#include "kiln/assets/asset_cache.h"

#include <algorithm>
#include <utility>

#include "kiln/assets/geometry_cache.h"
#include "kiln/core/text.h"
#include "kiln/platform/file_time.h"

namespace kiln {
namespace {

uint64_t size_of(const std::shared_ptr<const Texture>& texture) {
    if (texture == nullptr) return 0;
    uint64_t size = 0;
    for (const auto& level : texture->levels) size += level.size();
    for (const auto& level : texture->agreement) size += level.size();
    return size;
}

uint64_t size_of(const std::shared_ptr<const CopyTiles>& copies) {
    return copies->copies().size_bytes();
}

uint64_t size_of(const AssetCache::LoadedModel& loaded) {
    uint64_t size = 0;
    for (const Model::Part& part : loaded.model.parts) {
        size += part.geometry->vertices.size() * sizeof(Vertex) +
                part.geometry->indices.size() * sizeof(uint32_t) +
                part.geometry->shapes.moves.size() * sizeof(ShapeMove);
    }
    for (const TexturedMaterial& material : loaded.model.materials) {
        for (const auto& texture : material.textures) size += size_of(texture);
    }
    if (loaded.model.terrain) size += loaded.model.terrain->heights.size() * sizeof(uint16_t);
    return size;
}

}  // namespace

template <typename T>
bool AssetCache::outdated(const std::string& path, Entry<T>& entry) const {
    const auto now = std::chrono::steady_clock::now();
    if (entry.value && now - entry.checked < check_every_) return false;
    entry.checked = now;
    std::error_code error;
    const auto time = file_time(root_ / path, error);
    // Editors often replace a file, so it can be gone for a moment.
    if (error && entry.value) return false;
    if (entry.value && time == entry.time) return false;
    entry.time = time;
    return true;
}

template <typename T, typename Load>
bool AssetCache::renew(const std::string& path, Entry<T>& entry, Load load, Errors& errors) {
    // Everything new is also sent to the GPU, so a frame that should be quick only takes some.
    constexpr uint64_t kPerFrame = uint64_t{16} << 20;
    entry.used = std::chrono::steady_clock::now();
    if (!entry.loading.valid()) {
        if (!entry.problems.empty() && entry.round == round_) {
            // Others have already found out in this frame.
            report(entry.problems, entry.value != nullptr, errors);
            return false;
        }
        if (!outdated(path, entry)) return false;
        entry.loading = background_.run(std::move(load));
    }
    if (waits_ && !collects_) entry.loading.wait();
    if (is_ready(entry.loading) && (waits_ || taken_ < kPerFrame)) {
        Result<T> loaded = entry.loading.get();
        entry.problems.clear();
        if (loaded.ok()) {
            entry.value = std::make_unique<T>(std::move(loaded.value()));
            taken_ += size_of(*entry.value);
            return true;
        }
        // It is tried again in the next frame.
        report({loaded.error()}, entry.value != nullptr, errors);
        if (!entry.value) {
            entry.problems = {loaded.error()};
            entry.round = round_;
        }
        return false;
    }
    ++missing_;
    if (!entry.value) ++absent_;
    if (waits_) {
        // Whoever asks next in this round can find it ready, and takes it.
        waiting_.push_back([&entry] {
            if (entry.loading.valid()) entry.loading.wait();
        });
    } else if (!entry.problems.empty()) {
        // Until another attempt works, the problem is still there.
        report(entry.problems, false, errors);
    }
    return false;
}

void AssetCache::start() {
    collects_ = true;
    missing_ = 0;
    taken_ = 0;
}

bool AssetCache::finish() {
    for (const auto& wait : waiting_) wait();
    waiting_.clear();
    collects_ = false;
    if (waits_ && missing_ > 0) return true;
    ++round_;
    release_unused();
    return false;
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
    const size_t absent_before = absent_;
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
    if (!material.layer_weights.empty()) {
        material.weights = texture(material.layer_weights, TextureUse::kWeights, errors);
    }
    material.is_loading = absent_ > absent_before;
    if (!material.shader.empty()) {
        material.custom = shader(material.shader, errors);
        if (material.custom) material.custom_values = material.custom->values(material.parameters);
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
    Entry<std::shared_ptr<const Texture>>& entry = textures_[{path, use}];
    renew(path, entry, [file = root_ / path, use] { return load_texture(file, use); }, errors);
    return entry.value ? *entry.value : nullptr;
}

std::shared_ptr<const CopyTiles> AssetCache::copies(const std::string& path, Errors& errors) {
    using Tiles = std::shared_ptr<const CopyTiles>;
    const auto load = [file = root_ / path]() -> Result<Tiles> {
        Errors problems;
        const std::vector<Copy> copies = load_copies(file, problems);
        if (!problems.empty()) return problems.front();
        return Tiles(std::make_shared<CopyTiles>(copies));
    };
    Entry<Tiles>& entry = copies_[path];
    renew(path, entry, load, errors);
    return entry.value ? *entry.value : nullptr;
}

std::shared_ptr<const CopyTiles> AssetCache::cover(const std::shared_ptr<const Terrain>& terrain,
                                                   const std::string& weights, uint32_t layer,
                                                   uint32_t layers, const CoverSettings& settings,
                                                   Errors& errors) {
    using Tiles = std::shared_ptr<const CopyTiles>;
    auto found = std::find_if(covers_.begin(), covers_.end(), [&](const CoverEntry& entry) {
        return entry.terrain == terrain && entry.weights == weights && entry.layer == layer &&
               entry.layers == layers && entry.settings == settings;
    });
    if (found == covers_.end()) {
        found = covers_.emplace(covers_.end());
        found->terrain = terrain;
        found->weights = weights;
        found->layer = layer;
        found->layers = layers;
        found->settings = settings;
    }
    const auto load = [=, file = root_ / weights]() -> Result<Tiles> {
        CoverMask mask;
        if (!weights.empty()) {
            const Result<std::shared_ptr<const Texture>> image =
                load_texture(file, TextureUse::kPicture);
            if (!image.ok()) return image.error();
            const Texture& pixels = *image.value();
            mask = {pixels.width, pixels.height, {}};
            mask.pixels.resize(size_t{pixels.width} * pixels.height);
            for (size_t i = 0; i < mask.pixels.size(); ++i) {
                // As in layer_weights in material.glsl.
                const uint8_t* const pixel = pixels.levels[0].data() + i * 4;
                uint32_t sum = 0;
                for (uint32_t k = 0; k < layers; ++k) sum += pixel[k];
                const uint32_t share = sum > 2 ? pixel[layer] * 255u / sum : layer == 0 ? 255u : 0u;
                mask.pixels[i] = static_cast<uint8_t>(share);
            }
        }
        Result<CopyTiles> grown = CopyTiles::grow(terrain, mask, settings);
        if (!grown.ok()) return grown.error();
        return Tiles(std::make_shared<CopyTiles>(std::move(grown.value())));
    };
    // Without an image, nothing on disk can change it.
    renew(weights, *found, load, errors);
    return found->value ? *found->value : nullptr;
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

std::shared_ptr<const CustomShader> AssetCache::shader(const std::string& path, Errors& errors) {
    const auto load = [&](const std::filesystem::path& file) {
        return CustomShader::load(file, path);
    };
    return shared(path, shaders_[path], load, errors);
}

TexturedMaterial AssetCache::image(const std::string& path, Errors& errors) {
    TexturedMaterial material;
    material.base_color = glm::vec3(1.0f);
    material.transparency = Transparency::kFade;
    material.base_color_texture = path;
    const size_t absent_before = absent_;
    material.textures[TexturedMaterial::kBaseColor] = texture(path, TextureUse::kPicture, errors);
    material.is_loading = absent_ > absent_before;
    return material;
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
            if (key.second != rig) continue;
            other.time = {};
            other.checked = {};
        }
    }
    std::shared_ptr<const Rig> bones;
    if (!rig.empty() && rigs_[rig].value) bones = std::make_shared<Rig>(*rigs_[rig].value);
    const auto load = [root = root_, path, bones]() -> Result<LoadedModel> {
        if (!bones) {
            Result<Model> ready = load_ready_model(root, path, geometry_cache());
            if (!ready.ok()) return ready.error();
            NumbersByName shapes = ready.value().shapes();
            return LoadedModel{std::move(ready.value()), 0, std::move(shapes)};
        }
        Result<Model> loaded = load_project_model(root, path);
        if (!loaded.ok()) return loaded.error();
        apply_rig(loaded.value(), *bones);
        for (Model::Part& part : loaded.value().parts) {
            Geometry geometry = *part.geometry;
            add_levels(geometry, geometry_cache());
            part.geometry = std::make_shared<Geometry>(std::move(geometry));
        }
        NumbersByName shapes = loaded.value().shapes();
        return LoadedModel{std::move(loaded.value()), 0, std::move(shapes)};
    };
    if (renew(path, entry, load, errors)) collect_meshes();
    return entry.value.get();
}

uint32_t AssetCache::grass(const GrassTuft& tuft) {
    auto found = std::find_if(tufts_.begin(), tufts_.end(),
                              [&](const TuftEntry& entry) { return entry.tuft == tuft; });
    if (found == tufts_.end()) {
        found = tufts_.emplace(tufts_.end());
        found->tuft = tuft;
        found->mesh = std::make_shared<Geometry>(make_grass_tuft(tuft));
        collect_meshes();
    }
    found->used = std::chrono::steady_clock::now();
    return found->place;
}

void AssetCache::collect_meshes() {
    meshes_.clear();
    for (auto& [name, entry] : models_) {
        if (!entry.value) continue;
        entry.value->first_mesh = static_cast<uint32_t>(meshes_.size());
        for (const Model::Part& part : entry.value->model.parts) meshes_.push_back(part.geometry);
    }
    for (TuftEntry& entry : tufts_) {
        entry.place = static_cast<uint32_t>(meshes_.size());
        meshes_.push_back(entry.mesh);
    }
}

// Something that a game shows again and again must not be loaded each time, so what is unused goes
// only when there is much of it.
void AssetCache::release_unused() {
    const auto now = std::chrono::steady_clock::now();
    if (now - released_ < std::min(kept_.unused, std::chrono::milliseconds(1000))) return;
    released_ = now;
    struct Unused {
        std::chrono::steady_clock::time_point used;
        uint64_t size;
        std::function<void()> drop;
    };
    std::vector<Unused> unused;
    uint64_t total = 0;
    const auto look_at = [&](auto& entries) {
        for (auto& [key, entry] : entries) {
            if (!entry.value || entry.loading.valid() || now - entry.used < kept_.unused) continue;
            const uint64_t size = size_of(*entry.value);
            total += size;
            unused.push_back({entry.used, size, [&entry] { entry.value.reset(); }});
        }
    };
    // Each of them keeps a landscape, and is quickly made again.
    std::erase_if(covers_, [&](const CoverEntry& entry) {
        return !entry.loading.valid() && now - entry.used >= kept_.unused;
    });
    const size_t dropped = std::erase_if(
        tufts_, [&](const TuftEntry& entry) { return now - entry.used >= kept_.unused; });
    if (dropped > 0) collect_meshes();
    look_at(textures_);
    look_at(copies_);
    look_at(models_);
    if (total <= kept_.bytes) return;
    std::sort(unused.begin(), unused.end(),
              [](const Unused& a, const Unused& b) { return a.used < b.used; });
    for (const Unused& one : unused) {
        if (total <= kept_.bytes) break;
        one.drop();
        total -= one.size;
    }
    collect_meshes();
}

std::vector<std::string> AssetCache::take_messages() {
    return std::exchange(messages_, {});
}

}  // namespace kiln
