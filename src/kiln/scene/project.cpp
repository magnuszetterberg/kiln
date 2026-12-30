#include "kiln/scene/project.h"
#include "kiln/scene/view_keys.h"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "kiln/assets/clip.h"
#include "kiln/assets/copies.h"
#include "kiln/assets/custom_shader.h"
#include "kiln/assets/model.h"
#include "kiln/assets/sky.h"
#include "kiln/assets/texture.h"
#include "kiln/core/input_names.h"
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

// Whether a shader of the game can be used here, and has these parameters. Returns what is wrong,
// or an error without a message. Mistakes inside of the file are found separately.
Error check_shader(const fs::path& root, const std::string& path, const NumbersByName& parameters,
                   bool for_picture) {
    if (path.empty()) {
        if (parameters.empty()) return {};
        return {"parameters need a shader", "set shader to a .glsl file, or remove them"};
    }
    if (!path.ends_with(kShaderSuffix) || !fs::is_regular_file(root / path)) {
        return {"there is no shader \"" + path + "\"",
                suggest(path, files_with_suffix(root, kShaderSuffix))};
    }
    const auto loaded = CustomShader::load(root / path, path);
    if (!loaded.ok()) return {};
    const CustomShader& shader = *loaded.value();
    if (for_picture && !shader.has_picture()) {
        return {"the shader \"" + path + "\" has no function for the picture",
                "add vec3 picture(vec2 uv), or use it in a material"};
    }
    if (!for_picture && !shader.has_surface() && !shader.has_vertex()) {
        return {"the shader \"" + path + "\" has no function for materials",
                "add void surface(inout Surface surface, Place at), or use it in a film component"};
    }
    std::vector<std::string> names;
    for (const auto& parameter : shader.parameters()) names.push_back(parameter.name);
    for (const auto& [name, value] : parameters) {
        if (std::find(names.begin(), names.end(), name) != names.end()) continue;
        return {"the shader \"" + path + "\" has no parameter \"" + name + "\"",
                names.empty() ? "add a line to it: uniform float " + name + " = 1.0;"
                              : suggest(name, names)};
    }
    return {};
}

// Checks what no single field can tell. Json is where the entity's components are written, but for
// a changed prefab it does not have all of them.
void check_components(const fs::path& root, const World& world, Entity entity, const Json& written,
                      const JsonDocument& document, Errors& errors) {
    const auto json_of = [&](const char* name) -> const Json& {
        return written.contains(name) ? written[name] : written;
    };
    if (const Mesh* mesh = world.get<Mesh>(entity)) {
        const Json& at = json_of("mesh");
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
    const auto check_file = [&](const Json& at, const std::string& path, const char* suffix,
                                const char* what) {
        if (path.ends_with(suffix) && fs::is_regular_file(root / path)) return;
        errors.push_back(document.error(at,
                                        std::string("there is no ") + what + " \"" + path + "\"",
                                        suggest(path, files_with_suffix(root, suffix))));
    };
    if (const Decal* decal = world.get<Decal>(entity)) {
        check_file(json_of("decal"), decal->material, kMaterialSuffix, "material");
    }
    if (const Mesh* mesh = world.get<Mesh>(entity); mesh != nullptr && !mesh->copies.empty()) {
        check_file(json_of("mesh"), mesh->copies, kCopiesSuffix, "file with copies");
        if (!mesh->blend_shapes.empty()) {
            errors.push_back(document.error(json_of("mesh"),
                                            "a mesh with copies cannot have blend_shapes",
                                            "remove one of them, or use separate entities"));
        }
        if (const RigidBody* body = world.get<RigidBody>(entity);
            body != nullptr && body->type != BodyType::kStatic) {
            errors.push_back(document.error(json_of("mesh"), "a mesh with copies cannot move",
                                            "remove the rigid_body, or use separate entities"));
        }
    }
    const auto check_landscape = [&](const char* name) {
        const Entity parent = world.parent(entity);
        const Mesh* const land = world.alive(parent) ? world.get<Mesh>(parent) : nullptr;
        if (land != nullptr && land->source.ends_with(kTerrainSuffix)) return;
        errors.push_back(
            document.error(json_of(name), std::string(name) + " needs a landscape to grow on",
                           "make this entity a child of the one with the .terrain.json mesh"));
    };
    if (world.get<Grass>(entity) != nullptr) check_landscape("grass");
    if (const GroundCover* cover = world.get<GroundCover>(entity)) {
        check_landscape("ground_cover");
        if (!cover->material.empty()) {
            check_file(json_of("ground_cover"), cover->material, kMaterialSuffix, "material");
        }
        if (!is_builtin_mesh(cover->source) && !fs::is_regular_file(root / cover->source)) {
            errors.push_back(document.error(json_of("ground_cover"),
                                            "mesh \"" + cover->source + "\" does not exist"));
        }
    }
    if (const Mesh* mesh = world.get<Mesh>(entity); mesh != nullptr && !mesh->rig.empty()) {
        check_file(json_of("mesh"), mesh->rig, kRigSuffix, "rig");
    }
    if (const Film* film = world.get<Film>(entity)) {
        const Error problem = check_shader(root, film->shader, film->parameters, true);
        if (!problem.message.empty()) {
            errors.push_back(document.error(json_of("film"), problem.message, problem.hint));
        }
    }
    if (const Mesh* mesh = world.get<Mesh>(entity); mesh != nullptr && !mesh->parameters.empty() &&
                                                    fs::is_regular_file(root / mesh->material)) {
        Errors known;
        const Material material = load_material(root / mesh->material, known);
        const Error problem = check_shader(root, material.shader, mesh->parameters, false);
        if (!problem.message.empty()) {
            errors.push_back(document.error(json_of("mesh"), problem.message, problem.hint));
        }
    }
    if (const UiImage* image = world.get<UiImage>(entity);
        image != nullptr && !fs::is_regular_file(root / image->source)) {
        errors.push_back(
            document.error(json_of("image"), "there is no image \"" + image->source + "\"",
                           suggest(image->source, files_with_suffix(root, texture_suffixes()))));
    }
    if (const Text* text = world.get<Text>(entity);
        text != nullptr && !text->font.empty() && !fs::is_regular_file(root / text->font)) {
        errors.push_back(document.error(json_of("text"), "there is no font \"" + text->font + "\"",
                                        suggest(text->font, files_with_suffix(root, ".ttf"))));
    }
    if (const Particles* particles = world.get<Particles>(entity)) {
        const bool needs_image = particles->look == ParticleLook::kImage;
        if (needs_image &&
            (particles->image.empty() || !fs::is_regular_file(root / particles->image))) {
            errors.push_back(document.error(
                json_of("particles"), "there is no image \"" + particles->image + "\"",
                suggest(particles->image, files_with_suffix(root, texture_suffixes()))));
        }
    }
    if (const Animator* animator = world.get<Animator>(entity)) {
        for (const std::string& animation : {animator->animation, animator->blend_animation}) {
            if (animation.empty() || animation.find('#') != std::string::npos) continue;
            check_file(json_of("animator"), animation, kAnimationSuffix, "animation");
        }
        if (world.get<Mesh>(entity) == nullptr) {
            errors.push_back(document.error(json_of("animator"), "an animator needs a mesh",
                                            "add a mesh component to this entity"));
        }
    }
    if (const Script* script = world.get<Script>(entity)) {
        if (!script->source.empty() && !fs::is_regular_file(root / script->source)) {
            errors.push_back(document.error(
                json_of("script"), "script \"" + script->source + "\" does not exist",
                suggest(script->source, files_with_suffix(root, ".lua"))));
        }
    }
    if (const Environment* environment = world.get<Environment>(entity)) {
        if (!environment->image.empty() &&
            (!is_sky_file(environment->image) || !fs::is_regular_file(root / environment->image))) {
            errors.push_back(document.error(
                json_of("environment"), "there is no .hdr file \"" + environment->image + "\"",
                suggest(environment->image, files_with_suffix(root, sky_suffixes()))));
        }
    }
    if (const AudioSource* source = world.get<AudioSource>(entity)) {
        if (!source->clip.empty() &&
            (!is_clip_file(source->clip) || !fs::is_regular_file(root / source->clip))) {
            errors.push_back(document.error(
                json_of("audio_source"), "there is no sound file \"" + source->clip + "\"",
                suggest(source->clip, files_with_suffix(root, clip_suffixes()))));
        }
        if (source->max_distance <= source->min_distance) {
            errors.push_back(
                document.error(json_of("audio_source"),
                               "audio_source.max_distance must be larger than min_distance",
                               "increase max_distance or decrease min_distance"));
        }
    }
    if (const AudioEffect* effect = world.get<AudioEffect>(entity)) {
        if (effect->applies_to == AudioEffectTarget::kSource &&
            world.get<AudioSource>(entity) == nullptr) {
            errors.push_back(document.error(
                json_of("audio_effect"), "audio_effect has no audio_source to change",
                "add an audio_source to this entity, or set applies_to to group or everything"));
        }
        if (effect->applies_to == AudioEffectTarget::kGroup && effect->group.empty()) {
            errors.push_back(document.error(json_of("audio_effect"),
                                            "audio_effect applies to a group, but names none",
                                            "set group to a name from audio_groups"));
        }
    }
    for (const char* name :
         {"text", "image", "button", "slider", "toggle", "text_input", "scroll"}) {
        if (written.contains(name) && world.get<UiBox>(entity) == nullptr) {
            errors.push_back(document.error(json_of(name),
                                            std::string(name) + " needs a ui component",
                                            "add \"ui\": {} to this entity"));
        }
    }
    if (written.contains("text_input") && world.get<Text>(entity) == nullptr) {
        errors.push_back(document.error(json_of("text_input"), "text_input needs a text component",
                                        "add \"text\": {} to this entity"));
    }
    if (const Slider* slider = world.get<Slider>(entity);
        slider != nullptr && slider->max <= slider->min) {
        errors.push_back(document.error(json_of("slider"), "slider.max must be larger than min",
                                        "increase max or decrease min"));
    }
    if (const Collider* collider = world.get<Collider>(entity);
        collider != nullptr &&
        (collider->shape == ColliderShape::kMesh || collider->shape == ColliderShape::kHull)) {
        const Mesh* mesh = world.get<Mesh>(entity);
        const std::string source =
            collider->source.empty() && mesh != nullptr ? mesh->source : collider->source;
        const RigidBody* body = world.get<RigidBody>(entity);
        if (!is_builtin_mesh(source) &&
            (!is_model_file(source) || !fs::is_regular_file(root / source))) {
            errors.push_back(document.error(json_of("collider"),
                                            "the collider has no mesh \"" + source + "\"",
                                            "set collider.source, or add a mesh component"));
        } else if (collider->shape == ColliderShape::kMesh && body != nullptr &&
                   body->type != BodyType::kStatic) {
            errors.push_back(document.error(json_of("collider"),
                                            "a collider with the shape \"mesh\" cannot move",
                                            "use the shape \"hull\", or remove the rigid_body"));
        }
    }
    if (const Joint* joint = world.get<Joint>(entity)) {
        const RigidBody* body = world.get<RigidBody>(entity);
        if (body == nullptr || body->type != BodyType::kDynamic) {
            errors.push_back(document.error(json_of("joint"), "a joint needs a dynamic rigid_body",
                                            "add \"rigid_body\": {} to this entity"));
        }
        if (joint->axis == glm::vec3(0.0f)) {
            errors.push_back(document.error(json_of("joint"), "joint.axis must have a direction",
                                            "for example [0, 1, 0]"));
        }
        if (joint->min > joint->max ||
            (joint->min < joint->max && (joint->start < joint->min || joint->start > joint->max))) {
            errors.push_back(document.error(json_of("joint"),
                                            "joint.start must be between min and max",
                                            "it is 0 if it is left out"));
        }
        const Entity other = joint_partner(world, entity, *joint);
        if (!joint->to.empty() && !has_body(world, other)) {
            const bool exists = world.alive(other);
            errors.push_back(document.error(
                json_of("joint"),
                exists ? "\"" + joint->to + "\" has no collider, so nothing can be joined to it"
                       : "there is no entity \"" + joint->to + "\"",
                exists ? "add a collider component to it" : suggest(joint->to, world.names())));
        }
    }
    if (world.get<RosCamera>(entity) != nullptr && world.get<Camera>(entity) == nullptr) {
        errors.push_back(document.error(json_of("ros_camera"), "a ros_camera needs a camera",
                                        "add \"camera\": {} to this entity"));
    }
    for (const char* name : {"ros_imu", "ros_odometry", "ros_twist"}) {
        const RigidBody* body = world.get<RigidBody>(entity);
        if (written.contains(name) && (body == nullptr || body->type != BodyType::kDynamic)) {
            errors.push_back(document.error(
                json_of(name), std::string("a ") + name + " needs a dynamic rigid_body",
                "add \"rigid_body\": {} to this entity"));
        }
    }
    if (const RosLidar* lidar = world.get<RosLidar>(entity);
        lidar != nullptr &&
        (lidar->min_angle >= lidar->max_angle || lidar->min_range >= lidar->max_range ||
         lidar->min_elevation > lidar->max_elevation)) {
        errors.push_back(document.error(json_of("ros_lidar"),
                                        "the angles and ranges of a ros_lidar must go from low to "
                                        "high",
                                        "for example min_angle -90 and max_angle 90"));
    }
    if (world.get<Vehicle>(entity) != nullptr) {
        const RigidBody* body = world.get<RigidBody>(entity);
        if (body == nullptr || body->type != BodyType::kDynamic) {
            errors.push_back(document.error(json_of("vehicle"),
                                            "a vehicle needs a dynamic rigid_body",
                                            "add \"rigid_body\": {\"mass\": 1200}"));
        }
    }
    if (const Collider* own = world.get<Collider>(entity);
        world.get<RigidBody>(entity) != nullptr) {
        const std::vector<Entity> all = world.with<Collider>();
        const bool has_parts = std::any_of(all.begin(), all.end(), [&](Entity other) {
            return other != entity && world.get<Collider>(other)->part &&
                   body_of(world, other) == entity;
        });
        if (own == nullptr && !has_parts) {
            errors.push_back(document.error(json_of("rigid_body"), "a rigid_body needs a collider",
                                            "add a collider component to this entity"));
        }
        if (own != nullptr && own->part) {
            errors.push_back(document.error(json_of("collider"),
                                            "a collider that is a part cannot have a rigid_body",
                                            "remove \"part\", or move the rigid_body to a parent"));
        }
    } else if (own != nullptr && own->part && !world.alive(body_of(world, entity))) {
        errors.push_back(document.error(json_of("collider"), "no parent of this part has a body",
                                        "add a rigid_body to a parent, or remove \"part\""));
    }
    if (const Camera* camera = world.get<Camera>(entity)) {
        if (camera->far_plane <= camera->near_plane) {
            errors.push_back(document.error(json_of("camera"),
                                            "camera.far must be larger than near",
                                            "increase far or decrease near"));
        }
    }
    if (const Light* light = world.get<Light>(entity)) {
        if (light->type == LightType::kSpot && light->outer_angle < light->inner_angle) {
            errors.push_back(document.error(json_of("light"),
                                            "light.outer_angle must not be below inner_angle",
                                            "increase outer_angle or decrease inner_angle"));
        }
    }
}

void read_components(World& world, Entity entity, const Json& json, const JsonDocument& document,
                     Errors& errors) {
    for (const auto& item : json.items()) {
        if (item.key() == "parent" || item.key() == "prefab") continue;
        const ComponentType* type = world.find_component_type(item.key());
        if (type == nullptr) {
            std::vector<std::string> names = world.component_names();
            names.emplace_back("parent");
            names.emplace_back("prefab");
            errors.push_back(document.error(item.value(),
                                            "there is no component \"" + item.key() + "\"",
                                            suggest(item.key(), names)));
            continue;
        }
        const bool exists = world.get(*type, entity) != nullptr;
        read_struct(type->layout, world.add(*type, entity), item.value(), document, errors, exists);
    }
}

// Names in a prefab file are relative to the entity that uses it, which is what prefix stands for.
void read_parent(World& world, Entity entity, const std::string& prefix, const Json& json,
                 const JsonDocument& document, Errors& errors) {
    if (!json.contains("parent")) return;
    const Json& value = json["parent"];
    if (!value.is_string()) {
        errors.push_back(document.error(value, "parent must be the name of an entity"));
        return;
    }
    const std::string name = value.get<std::string>();
    const Entity parent = world.find(prefix + name);
    if (!world.alive(parent)) {
        errors.push_back(document.error(value, "parent \"" + name + "\" does not exist",
                                        suggest(name, world.names())));
    } else if (!world.set_parent(entity, parent)) {
        errors.push_back(document.error(
            value, "\"" + world.name(entity) + "\" cannot be below itself in the hierarchy",
            "remove one of the parent fields in the loop"));
    }
}

// Uses of prefabs are checked when they are added, because only that place knows their changes.
void check_entity(const fs::path& root, const World& world, const std::string& name,
                  const Json& json, const JsonDocument& document, Errors& errors) {
    const Entity entity = world.find(name);
    if (!json.is_object() || json.contains("prefab") || !world.alive(entity)) return;
    check_components(root, world, entity, json, document, errors);
}

// The "entities" of a scene or prefab file, or null.
const Json* entities_of(const JsonDocument& document, Errors& errors) {
    const Json& scene = document.root;
    if (!scene.is_object() || !scene.contains("entities") || !scene["entities"].is_object()) {
        errors.push_back(document.error(scene, "a scene needs an \"entities\" object",
                                        "write {\"entities\": {\"name\": {...}}}"));
        return nullptr;
    }
    for (const auto& item : scene.items()) {
        if (item.key() != "entities") {
            errors.push_back(document.error(item.value(),
                                            "a scene has no field \"" + item.key() + "\"",
                                            "the only field is \"entities\""));
        }
    }
    return &scene["entities"];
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

PictureArea picture_area(uint32_t width, uint32_t height, float aspect) {
    const glm::uvec2 screen(width, height);
    if (aspect <= 0.0f) return {{}, screen};
    // Bars on both sides are equally large, and half the size of the picture is a whole number.
    const auto fit = [](float wanted, uint32_t available) {
        const uint32_t bar = static_cast<uint32_t>(
            std::max(0.0f, std::round((static_cast<float>(available) - wanted) * 0.5f)));
        return std::max(available - 2 * std::min(bar, available / 2), 1u);
    };
    const glm::uvec2 size(fit(static_cast<float>(height) * aspect, width),
                          fit(static_cast<float>(width) / aspect, height));
    return {(screen - size) / 2u, size};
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
            .field(&ProjectSettings::picture_aspect, "picture_aspect",
                   "Shape of the picture as width / height, with black bars around it: 2.39 for "
                   "cinema, 1.78 for television. Everything, also UI, stays between the bars, and "
                   "what they cover costs no time. 0 fills the window",
                   {.min = 0.0f, .max = 10.0f})
            .field(&ProjectSettings::render_scale, "render_scale",
                   "Draw at this share of the window's width and height, then enlarge. 0.67 is "
                   "about twice as fast as 1",
                   {.min = 0.25f, .max = 1.0f})
            .field(
                &ProjectSettings::shadow_resolution, "shadow_resolution",
                "Largest width and height of a shadow map in pixels. 1024 is faster than 2048, but "
                "shadow edges are softer and less exact",
                {.min = 128.0f, .max = 8192.0f})
            .field(&ProjectSettings::ambient_occlusion, "ambient_occlusion",
                   "Darken corners and gaps that little light from around gets into")
            .field(&ProjectSettings::bounced_light, "bounced_light",
                   "Use the light_probes of scenes. Without them, light from the sky is everywhere")
            .field(&ProjectSettings::show_statistics, "show_statistics",
                   "Always show the time that pictures take on the GPU and the CPU, the memory in "
                   "use, and how long the game froze, in the window and in films")
            .field(&ProjectSettings::capture_mouse, "capture_mouse",
                   "For games where the mouse looks around: a click in the window hides the mouse "
                   "and holds on to it, so that input.mouse() has no limits. Escape lets go. Until "
                   "the click, the mouse does nothing in the game")
            .field(&ProjectSettings::raw_mouse, "raw_mouse",
                   "While the mouse is captured, use what it really measures, without the "
                   "acceleration of the desktop, where the system can do that")
            .field(&ProjectSettings::mouse_sensitivity, "mouse_sensitivity",
                   "How far a captured mouse moves: 2 is twice as far",
                   {.min = 0.01f, .max = 100.0f})
            .field(&ProjectSettings::mouse_smoothing, "mouse_smoothing",
                   "Spreads each movement of a captured mouse, and of the one that turns the free "
                   "camera, over about this many milliseconds. More is smoother, but feels slower. "
                   "0 turns it off",
                   {.min = 0.0f, .max = 500.0f})
            .field(&ProjectSettings::audio_groups, "audio_groups",
                   "Volume of each group of sounds, for example {\"music\": 0.5, \"effects\": 1}",
                   {.min = 0.0f, .max = 10.0f})
            .field(&ProjectSettings::actions, "actions",
                   "Names for things the player can do, each with the keys, buttons, and axes that "
                   "do it. A - in front turns the value around, for example {\"jump\": [\"space\", "
                   "\"pad1_a\"], \"steer\": [\"pad1_left_x\", \"d\", \"-a\"]}")
            .field(&ProjectSettings::view_keys, "view_keys",
                   "Other keys for what every game has: help (f1), statistics (f3), free_camera "
                   "(f4), shadows (f5), ambient_occlusion (f6), textures (f7), wireframe (f8), "
                   "reflections (f9), bounced_light (f10), and fullscreen (f11), for example "
                   "{\"shadows\": [\"b\"], \"wireframe\": []}. An empty list turns one off. Keys "
                   "that actions use stay with the game")
            .field(
                &ProjectSettings::view_keys_in_export, "view_keys_in_export",
                "Whether exported games have all view_keys. Otherwise, they only have fullscreen")
            .field(&ProjectSettings::extensions, "extensions",
                   "Native libraries that add to Kiln: paths of .extension.json files, each with "
                   "its settings, for example {\"extensions/face/face.extension.json\": {}}. Their "
                   "code runs whenever the project is loaded, also by kiln validate, so only use "
                   "those you trust")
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
            .field(
                &Material::refraction, "refraction",
                "Glass: refractive index, which bends what is behind. 1 for none, 1.33 for water, "
                "1.5 for glass. Rough glass then blurs too",
                {.min = 1.0f, .max = 3.0f})
            .field(
                &Material::thickness, "thickness",
                "Glass with refraction: how many meters of glass light goes through. At least the "
                "depth of the mesh if it is solid, and less if it is a sheet or hollow",
                {.min = 0.0f})
            .choice(
                &Material::finish, "finish",
                {"plain", "clear_coat", "skin", "cloth", "brushed", "leaf"},
                "clear_coat: a second, glossy layer, as on car paint. skin: light spreads below "
                "the surface, also in wax and marble. cloth: soft light on the edges, as on "
                "velvet. brushed: metal whose highlights are stretched across fine scratches, "
                "which run along U of the images. leaf: light shines through, as through leaves, "
                "grass, and paper")
            .field(&Material::finish_strength, "finish_strength", "How much of the finish there is",
                   {.min = 0.0f, .max = 1.0f})
            .field(
                &Material::finish_roughness, "finish_roughness",
                "Clear coat: roughness of the upper layer. Cloth: how far the soft light reaches "
                "in from the edges; try 0.3",
                {.min = 0.0f, .max = 1.0f})
            .field(&Material::finish_tint, "finish_tint",
                   "Cloth: 0 for white light on the edges, 1 for the color of the cloth",
                   {.min = 0.0f, .max = 1.0f})
            .field(&Material::spread, "spread",
                   "Skin: how many meters light spreads. About 0.01 for a face, more for wax",
                   {.min = 0.0f, .max = 0.1f})
            .field(&Material::double_sided, "double_sided",
                   "Shows the back of surfaces too, for thin things such as leaves")
            .field(&Material::layers, "layers",
                   "Up to 4 other material files to blend, such as grass, gravel, and rock. Their "
                   "own tiling applies, and the color of this material tints the result")
            .field(&Material::layer_weights, "layer_weights",
                   "Path of an image that covers the mesh once. Red shows the first layer, green "
                   "the second, blue the third, and alpha the fourth")
            .field(&Material::waves, "waves",
                   "Moves like water: 0.05 for a pond, 0.2 for a lake, 0.5 for the sea. The waves "
                   "change how light falls on the surface, but not its shape",
                   {.min = 0.0f, .max = 2.0f})
            .field(&Material::wave_length, "wave_length", "Size of the largest waves in meters",
                   {.min = 0.01f})
            .field(
                &Material::shader, "shader",
                "Path of a .glsl file of your own that changes the surface, or moves its vertices")
            .field(
                &Material::parameters, "parameters",
                "Numbers for the shader, by the names of its uniforms, for example {\"speed\": 2}")
            .field(
                &Material::reach, "reach",
                "How many meters the shader moves vertices at most. Without it, things can vanish "
                "at the edge of the picture",
                {.min = 0.0f})
            .build();
    return type;
}

ComponentTypes ProjectSettings::component_types() const {
    return loaded_extensions != nullptr ? loaded_extensions->component_types()
                                        : builtin_component_types();
}

ProjectSettings load_project(const fs::path& root, Errors& errors) {
    if (!fs::is_regular_file(root / kProjectFile)) {
        errors.push_back({"this folder is not a Kiln project",
                          "run `kiln new <folder>`, or pass --project <folder>",
                          (root / kProjectFile).generic_string()});
        return {};
    }
    ProjectSettings settings;
    const Result<JsonDocument> document = load_json(root / kProjectFile);
    if (!document.ok()) {
        errors.push_back(document.error());
        return settings;
    }
    read_struct(project_type(), &settings, document.value().root, document.value(), errors);
    if (!settings.extensions.empty()) {
        settings.loaded_extensions = Extensions::load(root, document.value(), errors);
    }
    if (!settings.main_scene.empty() && !fs::is_regular_file(root / settings.main_scene)) {
        errors.push_back({"main_scene \"" + settings.main_scene + "\" does not exist",
                          suggest(settings.main_scene, files_with_suffix(root, kSceneSuffix)),
                          (root / kProjectFile).generic_string()});
    }
    for (const auto& [action, inputs] : settings.actions) {
        const auto fail = [&](const std::string& message, const std::string& hint) {
            errors.push_back({"action \"" + action + "\" " + message, hint,
                              (root / kProjectFile).generic_string()});
        };
        if (is_key(action) || is_axis(action)) fail("has the name of a key", "choose another name");
        for (const std::string& input : inputs) {
            const std::string name = input.starts_with('-') ? input.substr(1) : input;
            if (is_key(name) || is_axis(name)) continue;
            std::vector<std::string> names = key_names();
            names.insert(names.end(), axis_names().begin(), axis_names().end());
            fail("uses \"" + name + "\", which does not exist", suggest(name, names));
        }
    }
    check_view_keys(settings, (root / kProjectFile).generic_string(), errors);
    return settings;
}

Material load_material(const fs::path& path, Errors& errors) {
    return load_struct<Material>(path, material_type(), errors);
}

struct SceneLoader::Prefab {
    JsonDocument document;
    std::string root;  // name of the entity that has no parent
};

const SceneLoader::Prefab* SceneLoader::prefab(const std::string& path, Errors& errors) {
    const auto found = prefabs_.find(path);
    if (found != prefabs_.end()) return found->second.get();
    Result<JsonDocument> loaded = load_json(root_ / path);
    if (!loaded.ok()) {
        errors.push_back(loaded.error());
        return nullptr;
    }
    auto prefab = std::make_shared<Prefab>();
    prefab->document = std::move(loaded.value());
    const Json* entities = entities_of(prefab->document, errors);
    if (entities == nullptr) return nullptr;
    for (const auto& item : entities->items()) {
        if (item.value().is_object() && item.value().contains("parent")) continue;
        if (!prefab->root.empty()) {
            errors.push_back(prefab->document.error(
                item.value(), "a prefab can only have one entity without a parent",
                "add \"parent\": \"" + prefab->root + "\" to \"" + item.key() + "\""));
            return nullptr;
        }
        prefab->root = item.key();
    }
    if (prefab->root.empty()) {
        errors.push_back(prefab->document.error(prefab->document.root,
                                                "a prefab needs one entity without a parent"));
        return nullptr;
    }
    return (prefabs_[path] = std::move(prefab)).get();
}

// Everything except the parent, which may not exist yet, and what depends on other entities.
void SceneLoader::add_entity(World& world, const std::string& name, const Json& json,
                             const JsonDocument& document, int depth, Errors& errors) {
    if (!json.is_object()) {
        errors.push_back(document.error(json, "entity \"" + name + "\" must be an object",
                                        "write it as {\"component\": {...}}"));
        return;
    }
    if (json.contains("prefab")) {
        const Json& path = json["prefab"];
        if (!path.is_string()) {
            errors.push_back(document.error(path, "prefab must be the path of a file"));
            return;
        }
        add_prefab(world, name, path.get<std::string>(), json, document, depth, errors);
        return;
    }
    const Result<Entity> entity = world.create(name);
    if (!entity.ok()) {
        errors.push_back(document.error(json, entity.error().message, entity.error().hint));
        return;
    }
    read_components(world, entity.value(), json, document, errors);
}

Entity SceneLoader::add_prefab(World& world, const std::string& name, const std::string& path,
                               const Json& changes, const JsonDocument& source, int depth,
                               Errors& errors) {
    constexpr int kMaxDepth = 8;
    if (depth >= kMaxDepth) {
        errors.push_back(source.error(changes, "prefabs are nested too deeply",
                                      "does \"" + path + "\" contain itself?"));
        return {};
    }
    if (!path.ends_with(kPrefabSuffix) || !fs::is_regular_file(root_ / path)) {
        errors.push_back(source.error(changes.contains("prefab") ? changes["prefab"] : changes,
                                      "there is no prefab \"" + path + "\"",
                                      suggest(path, files_with_suffix(root_, kPrefabSuffix))));
        return {};
    }
    const Prefab* prefab = this->prefab(path, errors);
    if (prefab == nullptr) return {};
    const JsonDocument& document = prefab->document;
    const Json& entities = document.root["entities"];
    const auto full_name = [&](const std::string& part) {
        return part == prefab->root ? name : name + "/" + part;
    };
    for (const auto& item : entities.items()) {
        add_entity(world, full_name(item.key()), item.value(), document, depth + 1, errors);
    }
    const Entity root = world.find(name);
    for (const auto& item : entities.items()) {
        const Entity entity = world.find(full_name(item.key()));
        if (!world.alive(entity) || entity == root) continue;
        const bool below_root = item.value()["parent"] == prefab->root;
        if (below_root) {
            world.set_parent(entity, root);
        } else {
            read_parent(world, entity, name + "/", item.value(), document, errors);
        }
        world.set_part_of_prefab(entity);
    }
    for (const auto& item : entities.items()) {
        check_entity(root_, world, full_name(item.key()), item.value(), document, errors);
    }
    if (!world.alive(root)) return {};
    read_components(world, root, changes, source, errors);
    check_components(root_, world, root, changes, source, errors);
    world.set_prefab(root, {path, changes});
    return root;
}

void SceneLoader::load(World& world, const fs::path& path, Errors& errors) {
    const Result<JsonDocument> loaded = load_json(path);
    if (!loaded.ok()) {
        errors.push_back(loaded.error());
        return;
    }
    const JsonDocument& document = loaded.value();
    const Json* entities = entities_of(document, errors);
    if (entities == nullptr) return;
    // Every entity must exist before parents are resolved, so files can list them in any order.
    for (const auto& item : entities->items()) {
        add_entity(world, item.key(), item.value(), document, 0, errors);
    }
    for (const auto& item : entities->items()) {
        const Entity entity = world.find(item.key());
        if (world.alive(entity)) read_parent(world, entity, "", item.value(), document, errors);
    }
    for (const auto& item : entities->items()) {
        check_entity(root_, world, item.key(), item.value(), document, errors);
    }
}

Entity SceneLoader::spawn(World& world, const std::string& name, const std::string& prefab,
                          const Json& changes, Errors& errors) {
    JsonDocument source;
    source.root = changes;
    return add_prefab(world, name, prefab, source.root, source, 0, errors);
}

std::unique_ptr<World> load_scene(const fs::path& root, const fs::path& path, Errors& errors,
                                  ComponentTypes types) {
    auto world = std::make_unique<World>(std::move(types));
    SceneLoader(root).load(*world, path, errors);
    return world;
}

Json entity_to_json(const World& world, Entity entity) {
    Json json = Json::object();
    if (world.alive(world.parent(entity))) json["parent"] = world.name(world.parent(entity));
    for (const ComponentType& type : *world.component_types()) {
        if (const void* data = world.get(type, entity)) {
            json[type.layout.name] = write_struct(type.layout, data);
        }
    }
    return json;
}

Json scene_to_json(const World& world) {
    Json entities = Json::object();
    for (const Entity entity : world.entities()) {
        if (world.part_of_prefab(entity)) continue;
        const World::PrefabUse* prefab = world.prefab(entity);
        if (prefab == nullptr) {
            entities[world.name(entity)] = entity_to_json(world, entity);
            continue;
        }
        Json json = Json::object();
        if (world.alive(world.parent(entity))) json["parent"] = world.name(world.parent(entity));
        json["prefab"] = prefab->path;
        for (const ComponentType& type : *world.component_types()) {
            if (!prefab->changes.contains(type.layout.name)) continue;
            const void* data = world.get(type, entity);
            Json& fields = json[type.layout.name] = Json::object();
            for (const Field& field : type.layout.fields) {
                if (!prefab->changes[type.layout.name].contains(field.name)) continue;
                fields[field.name] = field.write(data);
            }
        }
        entities[world.name(entity)] = std::move(json);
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
              material.normal_texture, material.emissive_texture, material.layer_weights}) {
            if (texture.empty()) continue;
            if (!fs::is_regular_file(root / texture)) {
                errors.push_back({"image \"" + texture + "\" does not exist",
                                  suggest(texture, files_with_suffix(root, texture_suffixes())),
                                  (root / path).generic_string()});
                continue;
            }
            if (auto problem = check_image(root / texture)) errors.push_back(std::move(*problem));
        }
    }
    for (const std::string& path : files_with_suffix(root, kMaterialSuffix)) {
        Errors known;
        const Material material = load_material(root / path, known);
        const std::string file = (root / path).generic_string();
        if (material.layers.size() > Material::kMaxLayers) {
            errors.push_back({"a material can have 4 layers", "remove some", file});
        }
        if (material.layers.empty() != material.layer_weights.empty()) {
            errors.push_back({"layers and layer_weights need each other", "set both", file});
        }
        if (Error problem = check_shader(root, material.shader, material.parameters, false);
            !problem.message.empty()) {
            problem.file = file;
            errors.push_back(std::move(problem));
        }
        for (const std::string& layer : material.layers) {
            if (!layer.ends_with(kMaterialSuffix) || !fs::is_regular_file(root / layer)) {
                errors.push_back({"there is no material \"" + layer + "\"",
                                  suggest(layer, files_with_suffix(root, kMaterialSuffix)), file});
            } else if (!load_material(root / layer, known).layers.empty()) {
                errors.push_back({"the layer \"" + layer + "\" has layers itself",
                                  "use a material without layers", file});
            }
        }
    }
    for (const std::string& path : files_with_suffix(root, model_suffixes())) {
        const Result<Model> model = load_project_model(root, path);
        if (!model.ok()) errors.push_back(model.error());
    }
    for (const std::string& path : files_with_suffix(root, kShaderSuffix)) {
        const auto shader = CustomShader::load(root / path, path);
        if (!shader.ok()) errors.push_back(shader.error());
    }
    for (const std::string& path : files_with_suffix(root, kRigSuffix)) {
        load_rig(root / path, errors);
    }
    for (const std::string& path : files_with_suffix(root, kCopiesSuffix)) {
        load_copies(root / path, errors);
    }
    for (const std::string& path : files_with_suffix(root, kAnimationSuffix)) {
        load_animation(root / path, errors);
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
    for (const std::string& path : files_with_suffix(root, kPrefabSuffix)) {
        World world(settings.component_types());
        SceneLoader(root).spawn(world, "prefab", path, Json::object(), errors);
    }
    for (const std::string& path : files_with_suffix(root, kSceneSuffix)) {
        const auto world = load_scene(root, root / path, errors, settings.component_types());
        const auto check_group = [&](Entity entity, const std::string& group) {
            if (group.empty() || settings.audio_groups.contains(group)) return;
            errors.push_back(
                {"\"" + world->name(entity) + "\" uses the audio group \"" + group +
                     "\", which does not exist",
                 groups.empty() ? "add it to audio_groups in project.json" : suggest(group, groups),
                 (root / path).generic_string()});
        };
        for (const Entity entity : world->with<AudioSource>()) {
            check_group(entity, world->get<AudioSource>(entity)->group);
        }
        for (const Entity entity : world->with<AudioEffect>()) {
            check_group(entity, world->get<AudioEffect>(entity)->group);
        }
    }
    // A problem in a prefab turns up everywhere it is used.
    Errors different;
    for (Error& error : errors) {
        const bool known = std::any_of(different.begin(), different.end(), [&](const Error& other) {
            return other.message == error.message && other.file == error.file &&
                   other.line == error.line;
        });
        if (!known) different.push_back(std::move(error));
    }
    return different;
}

}  // namespace kiln
