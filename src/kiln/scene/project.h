#pragma once

#include <filesystem>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/scene/extensions.h"
#include "kiln/scene/struct_type.h"
#include "kiln/scene/world.h"

namespace kiln {

inline constexpr const char* kProjectFile = "project.json";
inline constexpr const char* kSceneSuffix = ".scene.json";
inline constexpr const char* kPrefabSuffix = ".prefab.json";
inline constexpr const char* kMaterialSuffix = ".material.json";

struct ProjectSettings {
    std::string name;
    std::string main_scene;
    int width = 1280;
    int height = 720;
    int tick_rate = 60;
    bool antialiasing = true;
    bool screen_reflections = true;
    float picture_aspect = 0.0f;
    float render_scale = 1.0f;
    int shadow_resolution = 2048;
    bool ambient_occlusion = true;
    bool bounced_light = true;
    bool show_statistics = false;
    bool capture_mouse = false;
    bool raw_mouse = true;
    float mouse_sensitivity = 1.0f;
    float mouse_smoothing = 10.0f;
    NumbersByName audio_groups;
    NamesByName actions;
    NamesByName view_keys;
    bool view_keys_in_export = false;
    ExtensionList extensions;

    // What load_project has found there. Null without extensions.
    std::shared_ptr<const Extensions> loaded_extensions;
    // For the worlds of this project.
    ComponentTypes component_types() const;
};

// The part of a screen that shows the game. The rest of it is black.
struct PictureArea {
    glm::uvec2 corner{0};  // at the top left
    glm::uvec2 size{0};
};
// An aspect of 0 uses the whole screen.
PictureArea picture_area(uint32_t width, uint32_t height, float aspect);

enum class Finish { kPlain, kClearCoat, kSkin, kCloth, kBrushed, kLeaf };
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
    float refraction = 1.0f;
    float thickness = 0.01f;
    Finish finish = Finish::kPlain;
    float finish_strength = 1.0f;
    float finish_roughness = 0.05f;
    float finish_tint = 0.0f;
    float spread = 0.01f;
    bool double_sided = false;
    std::vector<std::string> layers;
    std::string layer_weights;
    float waves = 0.0f;
    float wave_length = 12.0f;
    std::string shader;
    NumbersByName parameters;
    float reach = 0.0f;

    static constexpr size_t kMaxLayers = 4;
};

const StructType& project_type();
const StructType& material_type();

// Each loader reports every problem it finds, not only the first. Paths inside files are relative
// to the project root. Loading a project also loads its extensions.
ProjectSettings load_project(const std::filesystem::path& root, Errors& errors);
Material load_material(const std::filesystem::path& path, Errors& errors);
// Fills worlds from scene and prefab files. Prefab files are only read once.
class SceneLoader {
public:
    explicit SceneLoader(std::filesystem::path root) : root_(std::move(root)) {}

    void load(World& world, const std::filesystem::path& path, Errors& errors);
    // Adds the entities of a prefab: its root with this name, and the others below it as
    // "name/other". Changes are component fields that replace those of the root.
    Entity spawn(World& world, const std::string& name, const std::string& prefab,
                 const Json& changes, Errors& errors);

private:
    struct Prefab;

    const Prefab* prefab(const std::string& path, Errors& errors);
    Entity add_prefab(World& world, const std::string& name, const std::string& path,
                      const Json& changes, const JsonDocument& source, int depth, Errors& errors);
    void add_entity(World& world, const std::string& name, const Json& json,
                    const JsonDocument& document, int depth, Errors& errors);

    std::filesystem::path root_;
    std::map<std::string, std::shared_ptr<const Prefab>> prefabs_;
};

// Projects with extensions need ProjectSettings::component_types().
std::unique_ptr<World> load_scene(const std::filesystem::path& root,
                                  const std::filesystem::path& path, Errors& errors,
                                  ComponentTypes types = nullptr);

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
