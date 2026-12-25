#pragma once

#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/scene/struct_type.h"
#include "kiln/scene/world.h"

namespace kiln {

inline constexpr const char* kProjectFile = "project.json";
inline constexpr const char* kSceneSuffix = ".scene.json";
inline constexpr const char* kMaterialSuffix = ".material.json";

struct ProjectSettings {
    std::string name;
    std::string main_scene;
    int width = 1280;
    int height = 720;
    int tick_rate = 60;
    bool antialiasing = true;
    bool screen_reflections = true;
    float render_scale = 1.0f;
    NumbersByName audio_groups;
};

enum class Transparency { kNone, kCutout, kFade, kGlass };

struct Material {
    glm::vec3 base_color{0.8f};
    float metallic = 0.0f;
    float roughness = 0.5f;
    glm::vec3 emissive{0.0f};
    std::string base_color_texture;
    std::string metallic_roughness_texture;
    std::string normal_texture;
    std::string emissive_texture;
    float normal_strength = 1.0f;
    float tiling = 1.0f;
    Transparency transparency = Transparency::kNone;
    float opacity = 1.0f;
    float cutoff = 0.5f;
    bool double_sided = false;
};

const StructType& project_type();
const StructType& material_type();

// Each loader reports every problem it finds, not only the first. Paths inside files are relative
// to the project root.
ProjectSettings load_project(const std::filesystem::path& root, Errors& errors);
Material load_material(const std::filesystem::path& path, Errors& errors);
std::unique_ptr<World> load_scene(const std::filesystem::path& root,
                                  const std::filesystem::path& path, Errors& errors);

// Files below the root whose names end like this, as sorted paths relative to it. Skips hidden
// folders.
std::vector<std::string> files_with_suffix(const std::filesystem::path& root,
                                           std::string_view suffix);
std::vector<std::string> files_with_suffix(const std::filesystem::path& root,
                                           const std::vector<std::string>& suffixes);

Json scene_to_json(const World& world);
Json entity_to_json(const World& world, Entity entity);

// Checks project.json and every scene, material, mesh, image, and sound file below the root.
Errors validate_project(const std::filesystem::path& root);

}  // namespace kiln
