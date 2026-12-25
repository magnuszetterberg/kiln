#include "kiln/scene/project.h"

#include <algorithm>
#include <string_view>

#include "kiln/assets/clip.h"
#include "kiln/assets/model.h"
#include "kiln/assets/sky.h"
#include "kiln/assets/texture.h"
#include "kiln/core/text.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

template <typename T>
T load_struct(const fs::path& path, const StructType& type, Errors& errors) {
    T value;
    const Result<JsonDocument> document = load_json(path);
    if (document.ok()) {
        read_struct(type, &value, document.value().root, document.value(), errors);
    } else {
        errors.push_back(document.error());
    }
    return value;
}

void check_components(const fs::path& root, const World& world, Entity entity, const Json& json,
                      const JsonDocument& document, Errors& errors) {
    if (const Mesh* mesh = world.get<Mesh>(entity)) {
        const Json& at = json["mesh"];
        if (!mesh->source.empty() && !is_builtin_mesh(mesh->source) &&
            (!is_model_file(mesh->source) || !fs::is_regular_file(root / mesh->source))) {
            std::vector<std::string> names = builtin_meshes();
            const std::vector<std::string> files = files_with_suffix(root, model_suffixes());
            names.insert(names.end(), files.begin(), files.end());
            errors.push_back(document.error(at, "there is no mesh \"" + mesh->source + "\"",
                                            suggest(mesh->source, names)));
        }
        if (!mesh->material.empty() && !fs::is_regular_file(root / mesh->material)) {
            errors.push_back(
                document.error(at, "material \"" + mesh->material + "\" does not exist",
                               suggest(mesh->material, files_with_suffix(root, kMaterialSuffix))));
        }
    }
    if (const Script* script = world.get<Script>(entity)) {
        if (!script->source.empty() && !fs::is_regular_file(root / script->source)) {
            errors.push_back(
                document.error(json["script"], "script \"" + script->source + "\" does not exist",
                               suggest(script->source, files_with_suffix(root, ".lua"))));
        }
    }
    if (const Environment* environment = world.get<Environment>(entity)) {
        if (!environment->image.empty() &&
            (!is_sky_file(environment->image) || !fs::is_regular_file(root / environment->image))) {
            errors.push_back(document.error(
                json["environment"], "there is no .hdr file \"" + environment->image + "\"",
                suggest(environment->image, files_with_suffix(root, sky_suffixes()))));
        }
    }
    if (const AudioSource* source = world.get<AudioSource>(entity)) {
        if (!source->clip.empty() &&
            (!is_clip_file(source->clip) || !fs::is_regular_file(root / source->clip))) {
            errors.push_back(document.error(
                json["audio_source"], "there is no sound file \"" + source->clip + "\"",
                suggest(source->clip, files_with_suffix(root, clip_suffixes()))));
        }
        if (source->max_distance <= source->min_distance) {
            errors.push_back(document.error(
                json["audio_source"], "audio_source.max_distance must be larger than min_distance",
                "increase max_distance or decrease min_distance"));
        }
    }
    for (const char* name : {"text", "button"}) {
        if (json.contains(name) && !json.contains("ui")) {
            errors.push_back(document.error(json[name], std::string(name) + " needs a ui component",
                                            "add \"ui\": {} to this entity"));
        }
    }
    if (world.get<RigidBody>(entity) != nullptr && world.get<Collider>(entity) == nullptr) {
        errors.push_back(document.error(json["rigid_body"], "a rigid_body needs a collider",
                                        "add a collider component to this entity"));
    }
    if (const Camera* camera = world.get<Camera>(entity)) {
        if (camera->far_plane <= camera->near_plane) {
            errors.push_back(document.error(json["camera"], "camera.far must be larger than near",
                                            "increase far or decrease near"));
        }
    }
    if (const Light* light = world.get<Light>(entity)) {
        if (light->type == LightType::kSpot && light->outer_angle < light->inner_angle) {
            errors.push_back(document.error(json["light"],
                                            "light.outer_angle must not be below inner_angle",
                                            "increase outer_angle or decrease inner_angle"));
        }
    }
}

void read_components(World& world, Entity entity, const Json& json, const JsonDocument& document,
                     Errors& errors) {
    for (const auto& item : json.items()) {
        if (item.key() == "parent") continue;
        const ComponentType* type = find_component_type(item.key());
        if (type == nullptr) {
            std::vector<std::string> names = component_names();
            names.emplace_back("parent");
            errors.push_back(document.error(item.value(),
                                            "there is no component \"" + item.key() + "\"",
                                            suggest(item.key(), names)));
            continue;
        }
        read_struct(type->layout, world.add(*type, entity), item.value(), document, errors);
    }
}

void read_parent(World& world, Entity entity, const Json& json, const JsonDocument& document,
                 Errors& errors) {
    if (!json.contains("parent")) return;
    const Json& value = json["parent"];
    if (!value.is_string()) {
        errors.push_back(document.error(value, "parent must be the name of an entity"));
        return;
    }
    const std::string name = value.get<std::string>();
    const Entity parent = world.find(name);
    if (!world.alive(parent)) {
        errors.push_back(document.error(value, "parent \"" + name + "\" does not exist",
                                        suggest(name, world.names())));
    } else if (!world.set_parent(entity, parent)) {
        errors.push_back(document.error(
            value, "\"" + world.name(entity) + "\" cannot be below itself in the hierarchy",
            "remove one of the parent fields in the loop"));
    }
}

}  // namespace

std::vector<std::string> files_with_suffix(const fs::path& root, std::string_view suffix) {
    std::vector<std::string> found;
    std::error_code error;
    for (auto it = fs::recursive_directory_iterator(root, error);
         !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
        const std::string name = it->path().filename().string();
        if (it->is_directory() && name.starts_with('.')) {
            it.disable_recursion_pending();
        } else if (it->is_regular_file() && name.ends_with(suffix)) {
            found.push_back(it->path().lexically_relative(root).generic_string());
        }
    }
    std::sort(found.begin(), found.end());
    return found;
}

std::vector<std::string> files_with_suffix(const fs::path& root,
                                           const std::vector<std::string>& suffixes) {
    std::vector<std::string> found;
    for (const std::string& suffix : suffixes) {
        const std::vector<std::string> files = files_with_suffix(root, std::string_view(suffix));
        found.insert(found.end(), files.begin(), files.end());
    }
    return found;
}

const StructType& project_type() {
    static const StructType type =
        StructBuilder<ProjectSettings>("project", "Project settings, stored in project.json")
            .field(&ProjectSettings::name, "name", "Name of the game", {.required = true})
            .field(&ProjectSettings::main_scene, "main_scene",
                   "Path of the scene the game starts with", {.required = true})
            .field(&ProjectSettings::width, "width", "Window width in pixels",
                   {.min = 1.0f, .max = 16384.0f})
            .field(&ProjectSettings::height, "height", "Window height in pixels",
                   {.min = 1.0f, .max = 16384.0f})
            .field(&ProjectSettings::tick_rate, "tick_rate", "Fixed simulation steps per second",
                   {.min = 1.0f, .max = 1000.0f})
            .field(&ProjectSettings::antialiasing, "antialiasing",
                   "Smooth edges and noise by adding up frames")
            .field(&ProjectSettings::screen_reflections, "screen_reflections",
                   "Smooth surfaces reflect what is on the screen. Needs antialiasing")
            .field(&ProjectSettings::render_scale, "render_scale",
                   "Draw at this share of the window's width and height, then enlarge. 0.67 is "
                   "about twice as fast as 1",
                   {.min = 0.25f, .max = 1.0f})
            .field(&ProjectSettings::audio_groups, "audio_groups",
                   "Volume of each group of sounds, for example {\"music\": 0.5, \"effects\": 1}",
                   {.min = 0.0f, .max = 10.0f})
            .build();
    return type;
}

const StructType& material_type() {
    static const StructType type =
        StructBuilder<Material>("material", "Surface appearance, stored in a .material.json file")
            .field(&Material::base_color, "base_color", "Linear RGB color, each 0 to 1",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Material::metallic, "metallic", "0 for non-metals, 1 for metals",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Material::roughness, "roughness", "0 is mirror-smooth, 1 is fully rough",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Material::emissive, "emissive", "Linear RGB light given off; may exceed 1",
                   {.min = 0.0f})
            .field(&Material::base_color_texture, "base_color_texture",
                   "Path of an image, multiplied by base_color. Set that to [1, 1, 1] to see the "
                   "image as it is")
            .field(&Material::metallic_roughness_texture, "metallic_roughness_texture",
                   "Path of an image whose green is multiplied by roughness, and blue by metallic")
            .field(&Material::normal_texture, "normal_texture",
                   "Path of a normal map. Green points up in the image, as in glTF and OpenGL")
            .field(&Material::emissive_texture, "emissive_texture",
                   "Path of an image, multiplied by emissive")
            .field(&Material::normal_strength, "normal_strength", "How deep the normal map looks",
                   {.min = 0.0f})
            .field(&Material::tiling, "tiling", "How many times the images repeat", {.min = 0.001f})
            .choice(
                &Material::transparency, "transparency", {"none", "cutout", "fade", "glass"},
                "cutout: hides parts below cutoff, for leaves and fences. fade: everything gets "
                "fainter with opacity. glass: like fade, but reflections stay")
            .field(&Material::opacity, "opacity",
                   "0 is invisible, 1 is solid. Multiplied by the alpha of base_color_texture",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Material::cutoff, "cutoff",
                   "Cutout: parts with less opacity than this are gone", {.min = 0.0f, .max = 1.0f})
            .field(&Material::double_sided, "double_sided",
                   "Shows the back of surfaces too, for thin things such as leaves")
            .build();
    return type;
}

ProjectSettings load_project(const fs::path& root, Errors& errors) {
    if (!fs::is_regular_file(root / kProjectFile)) {
        errors.push_back({"this folder is not a Kiln project",
                          "run `kiln new <folder>`, or pass --project <folder>",
                          (root / kProjectFile).generic_string()});
        return {};
    }
    const auto settings = load_struct<ProjectSettings>(root / kProjectFile, project_type(), errors);
    if (!settings.main_scene.empty() && !fs::is_regular_file(root / settings.main_scene)) {
        errors.push_back({"main_scene \"" + settings.main_scene + "\" does not exist",
                          suggest(settings.main_scene, files_with_suffix(root, kSceneSuffix)),
                          (root / kProjectFile).generic_string()});
    }
    return settings;
}

Material load_material(const fs::path& path, Errors& errors) {
    return load_struct<Material>(path, material_type(), errors);
}

std::unique_ptr<World> load_scene(const fs::path& root, const fs::path& path, Errors& errors) {
    auto world = std::make_unique<World>();
    const Result<JsonDocument> loaded = load_json(path);
    if (!loaded.ok()) {
        errors.push_back(loaded.error());
        return world;
    }
    const JsonDocument& document = loaded.value();
    const Json& scene = document.root;
    if (!scene.is_object() || !scene.contains("entities") || !scene["entities"].is_object()) {
        errors.push_back(document.error(scene, "a scene needs an \"entities\" object",
                                        "write {\"entities\": {\"name\": {...}}}"));
        return world;
    }
    for (const auto& item : scene.items()) {
        if (item.key() != "entities") {
            errors.push_back(document.error(item.value(),
                                            "a scene has no field \"" + item.key() + "\"",
                                            "the only field is \"entities\""));
        }
    }
    const Json& entities = scene["entities"];
    // Every entity must exist before parents are resolved, so files can list them in any order.
    for (const auto& item : entities.items()) {
        const Result<Entity> entity = world->create(item.key());
        if (!entity.ok()) {
            errors.push_back(
                document.error(item.value(), entity.error().message, entity.error().hint));
        }
    }
    for (const auto& item : entities.items()) {
        const Entity entity = world->find(item.key());
        if (!world->alive(entity)) continue;
        if (!item.value().is_object()) {
            errors.push_back(document.error(item.value(),
                                            "entity \"" + item.key() + "\" must be an object",
                                            "write it as {\"component\": {...}}"));
            continue;
        }
        read_components(*world, entity, item.value(), document, errors);
        read_parent(*world, entity, item.value(), document, errors);
        check_components(root, *world, entity, item.value(), document, errors);
    }
    return world;
}

Json entity_to_json(const World& world, Entity entity) {
    Json json = Json::object();
    if (world.alive(world.parent(entity))) json["parent"] = world.name(world.parent(entity));
    for (const ComponentType& type : component_types()) {
        if (const void* data = world.get(type, entity)) {
            json[type.layout.name] = write_struct(type.layout, data);
        }
    }
    return json;
}

Json scene_to_json(const World& world) {
    Json entities = Json::object();
    for (const Entity entity : world.entities()) {
        entities[world.name(entity)] = entity_to_json(world, entity);
    }
    return {{"entities", std::move(entities)}};
}

Errors validate_project(const fs::path& root) {
    Errors errors;
    const ProjectSettings settings = load_project(root, errors);
    for (const std::string& path : files_with_suffix(root, kMaterialSuffix)) {
        const Material material = load_material(root / path, errors);
        if (material.opacity < 1.0f && material.transparency == Transparency::kNone) {
            errors.push_back({"opacity has no effect while transparency is \"none\"",
                              "set transparency to \"fade\" or \"glass\"",
                              (root / path).generic_string()});
        }
        for (const std::string& texture :
             {material.base_color_texture, material.metallic_roughness_texture,
              material.normal_texture, material.emissive_texture}) {
            if (texture.empty()) continue;
            if (!fs::is_regular_file(root / texture)) {
                errors.push_back({"image \"" + texture + "\" does not exist",
                                  suggest(texture, files_with_suffix(root, texture_suffixes())),
                                  (root / path).generic_string()});
                continue;
            }
            const auto loaded = load_texture(root / texture, TextureUse::kData);
            if (!loaded.ok()) errors.push_back(loaded.error());
        }
    }
    for (const std::string& path : files_with_suffix(root, model_suffixes())) {
        const Result<Model> model = load_model(root / path);
        if (!model.ok()) errors.push_back(model.error());
    }
    for (const std::string& path : files_with_suffix(root, clip_suffixes())) {
        const auto clip = load_clip(root / path);
        if (!clip.ok()) errors.push_back(clip.error());
    }
    for (const std::string& path : files_with_suffix(root, sky_suffixes())) {
        const auto sky = load_sky(root / path, false);
        if (!sky.ok()) errors.push_back(sky.error());
    }
    std::vector<std::string> groups;
    for (const auto& [name, volume] : settings.audio_groups) groups.push_back(name);
    for (const std::string& path : files_with_suffix(root, kSceneSuffix)) {
        const auto world = load_scene(root, root / path, errors);
        for (const Entity entity : world->with<AudioSource>()) {
            const std::string& group = world->get<AudioSource>(entity)->group;
            if (group.empty() || settings.audio_groups.contains(group)) continue;
            errors.push_back(
                {"\"" + world->name(entity) + "\" uses the audio group \"" + group +
                     "\", which does not exist",
                 groups.empty() ? "add it to audio_groups in project.json" : suggest(group, groups),
                 (root / path).generic_string()});
        }
    }
    return errors;
}

}  // namespace kiln
