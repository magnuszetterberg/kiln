#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "kiln/assets/animation.h"
#include "kiln/assets/custom_shader.h"
#include "kiln/assets/geometry.h"
#include "kiln/assets/geometry_cache.h"
#include "kiln/assets/terrain.h"
#include "kiln/assets/texture.h"
#include "kiln/core/result.h"
#include "kiln/scene/project.h"

namespace kiln {

// A material with its images. An image is null if the material does not use it.
struct TexturedMaterial : Material {
    enum Slot { kBaseColor, kMetallicRoughness, kNormal, kEmissive, kSlotCount };
    std::array<std::shared_ptr<const Texture>, kSlotCount> textures;
    // How much of each layer there is at every place. Null without layers.
    std::shared_ptr<const Texture> weights;
    // Where the layers are in the list of materials that this one is in.
    std::array<uint32_t, kMaxLayers> layer_materials{};
    // Null without a shader of the game.
    std::shared_ptr<const CustomShader> custom;
    CustomShader::Values custom_values{};
    // Whether some of it is not there yet, so that nothing should be drawn with it.
    bool is_loading = false;
};
TextureUse texture_use(TexturedMaterial::Slot slot, Transparency transparency);

// The contents of a mesh file, with every object moved to its place. Y is up and units are meters.
struct Model {
    struct Part {
        std::shared_ptr<const Geometry> geometry;
        uint32_t material = 0;  // index into materials
        uint32_t object = 0;    // index into objects
    };
    std::vector<Part> parts;
    // The names of the objects in the file. Those with several materials have several parts.
    std::vector<std::string> objects;
    // A landscape instead of parts, or null. It has the first material.
    std::shared_ptr<const Terrain> terrain;
    std::vector<TexturedMaterial> materials;
    // Null if nothing in the file can move.
    std::shared_ptr<const Skeleton> skeleton;
    std::vector<std::shared_ptr<const Animation>> animations;

    // The blend shapes of all parts, with the weights that they have in the file.
    NumbersByName shapes() const;
};

// File name endings that load_model reads.
const std::vector<std::string>& model_suffixes();

bool is_model_file(const std::filesystem::path& path);

// Without images, loading is faster, and textures are null.
// The path is relative to the root, which files inside other files are relative to as well.
Result<Model> load_project_model(const std::filesystem::path& root, const std::string& path,
                                 bool with_images = true);
// Loads a file that needs no others.
Result<Model> load_model(const std::filesystem::path& path, bool with_images = true);
// The same with levels for every part, which are kept on disk.
Result<Model> load_ready_model(const std::filesystem::path& root, const std::string& path,
                               const DiskCache& cache);

// Gives a model a skeleton, and attaches every vertex to the bones near it.
void apply_rig(Model& model, const Rig& rig);

}  // namespace kiln
