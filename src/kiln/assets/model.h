#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "kiln/assets/animation.h"
#include "kiln/assets/geometry.h"
#include "kiln/assets/texture.h"
#include "kiln/core/result.h"
#include "kiln/scene/project.h"

namespace kiln {

// A material with its images. An image is null if the material does not use it.
struct TexturedMaterial : Material {
    enum Slot { kBaseColor, kMetallicRoughness, kNormal, kEmissive, kSlotCount };
    std::array<std::shared_ptr<const Texture>, kSlotCount> textures;
};
TextureUse texture_use(TexturedMaterial::Slot slot, Transparency transparency);

// The contents of a mesh file, with every object moved to its place. Y is up and units are meters.
struct Model {
    struct Part {
        std::shared_ptr<const Geometry> geometry;
        uint32_t material = 0;  // index into materials
    };
    std::vector<Part> parts;
    std::vector<TexturedMaterial> materials;
    // Null if nothing in the file can move.
    std::shared_ptr<const Skeleton> skeleton;
    std::vector<std::shared_ptr<const Animation>> animations;
};

// File name endings that load_model reads.
const std::vector<std::string>& model_suffixes();

bool is_model_file(const std::filesystem::path& path);

// Without images, loading is faster, and textures are null.
Result<Model> load_model(const std::filesystem::path& path, bool with_images = true);

// Gives a model a skeleton, and attaches every vertex to the bones near it.
void apply_rig(Model& model, const Rig& rig);

}  // namespace kiln
