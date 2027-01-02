#include "kiln/render/render_scene.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <map>

#include "kiln/assets/waves.h"
#include "kiln/core/text.h"

namespace kiln {

void RenderScene::set_atmosphere(const Atmosphere& settings, float sea_height) {
    const Daylight day = daylight(settings);
    air = {settings, day, sea_height};
    for (const auto& [color, toward] :
         {std::pair(day.sun_on_ground, day.to_sun), std::pair(day.moon_on_ground, day.to_moon)}) {
        if (color == glm::vec3(0.0f)) continue;
        Light light;
        light.color = color * environment;
        light.shadow_distance = settings.shadow_distance;
        lights.push_back({light, glm::vec3(0.0f), -toward, glm::vec3(1.0f, 0.0f, 0.0f), true});
    }
}

namespace {

// What can be seen on one side of the picture.
class Shown {
public:
    Shown(const World& world, PictureSide side)
        : world_(world), side_(side), has_sides_(!world.with<CompareSide>().empty()) {}

    bool operator()(Entity entity) const {
        for (; has_sides_ && world_.alive(entity); entity = world_.parent(entity)) {
            const CompareSide* const only = world_.get<CompareSide>(entity);
            if (only != nullptr && only->side != side_) return false;
        }
        return true;
    }
    template <typename T>
    std::vector<Entity> with() const {
        std::vector<Entity> found = world_.with<T>();
        std::erase_if(found, [&](Entity entity) { return !(*this)(entity); });
        return found;
    }

private:
    const World& world_;
    PictureSide side_;
    bool has_sides_;
};

// The weight of each blend shape: at first what an extension, a script, or the scene says, then the
// animation, and then the mesh file. Null if all are 0.
RenderScene::Instance::ShapeWeights shape_weights(const BlendShapes& shapes,
                                                  const NumbersByName& chosen,
                                                  const World::AnimatedShapes* animated) {
    if (shapes.moves.empty()) return nullptr;
    auto weights = std::make_shared<std::vector<float>>(shapes.rest);
    const bool is_final = animated != nullptr && animated->is_final;
    for (size_t i = 0; i < shapes.names.size(); ++i) {
        const std::string& name = shapes.names[i];
        const auto own = chosen.empty() || is_final ? chosen.end() : chosen.find(name);
        if (own != chosen.end()) {
            (*weights)[i] = own->second;
        } else if (const float* const found =
                       animated != nullptr ? animated->find(name) : nullptr) {
            (*weights)[i] = *found;
        }
    }
    const bool at_rest =
        std::all_of(weights->begin(), weights->end(), [](float weight) { return weight == 0.0f; });
    if (at_rest) return nullptr;
    return weights;
}

uint64_t entity_id(Entity entity) {
    return uint64_t{entity.generation} << 32 | entity.index;
}

void add_fluids(RenderScene& scene, const World& world, const Shown& shown) {
    for (const Entity entity : shown.with<Fluid>()) {
        scene.fluids.push_back({glm::vec3(world.world_matrix(entity)[3]), *world.get<Fluid>(entity),
                                entity_id(entity)});
    }
    if (scene.fluids.empty()) return;
    const auto without_scale = [](glm::mat4 place, glm::vec3& scale) {
        for (int axis = 0; axis < 3; ++axis) {
            scale[axis] = std::max(glm::length(glm::vec3(place[axis])), 1e-6f);
            place[axis] /= scale[axis];
        }
        return place;
    };
    glm::vec3 scale;
    for (const Entity entity : shown.with<FluidSource>()) {
        scene.fluid_sources.push_back(
            {without_scale(world.world_matrix(entity), scale), *world.get<FluidSource>(entity)});
    }
    for (const Entity entity : shown.with<Collider>()) {
        const Collider& collider = *world.get<Collider>(entity);
        if (collider.sensor) continue;
        RenderScene::FluidBody body;
        body.id = entity_id(entity);
        body.place = without_scale(world.world_matrix(entity), scale);
        // As in physics: round shapes take the largest side.
        const float across = std::max(scale.x, scale.z);
        switch (collider.shape) {
            case ColliderShape::kBox:
                body.half = 0.5f * collider.size * scale;
                break;
            case ColliderShape::kSphere:
                body.half = glm::vec3(0.0f);
                body.round = collider.radius * std::max(across, scale.y);
                break;
            case ColliderShape::kCapsule:
                body.round = collider.radius * across;
                body.half = {0.0f, std::max(0.5f * collider.height * scale.y - body.round, 0.0f),
                             0.0f};
                break;
            case ColliderShape::kCylinder:
                body.cylinder = true;
                body.half = {collider.radius * across, 0.5f * collider.height * scale.y, 0.0f};
                break;
            case ColliderShape::kMesh:
            case ColliderShape::kHull:
                continue;
        }
        scene.fluid_bodies.push_back(body);
    }
}

// Everything but the UI. The settings of the camera are those of the lens.
RenderScene extract_side(const World& world, AssetCache& assets, PictureSide side, Entity lens,
                         const glm::mat4& camera_world, Errors& errors) {
    const Shown shown(world, side);
    RenderScene scene;
    scene.camera = *world.get<Camera>(lens);
    scene.camera_world = camera_world;
    scene.time = world.time();
    scene.cut = world.cuts();
    if (const AutoExposure* found = world.get<AutoExposure>(lens)) scene.auto_exposure = *found;
    if (const Film* film = world.get<Film>(lens)) {
        scene.film = *film;
        if (!film->shader.empty()) scene.picture_shader = assets.shader(film->shader, errors);
        if (scene.picture_shader) {
            scene.picture_values = scene.picture_shader->values(film->parameters);
        }
    }
    const std::vector<Entity> mirrors = shown.with<Mirror>();
    for (const Entity entity : mirrors) {
        const Mirror& mirror = *world.get<Mirror>(entity);
        scene.mirrors.push_back(
            {glm::vec3(world.world_matrix(entity)[3]), mirror.radius, mirror.resolution});
    }
    for (const Entity entity : shown.with<Water>()) {
        scene.waters.push_back(
            {water_place(world.world_matrix(entity)), *world.get<Water>(entity)});
    }
    for (const Entity entity : shown.with<Swarm>()) {
        scene.swarms.push_back({world.world_matrix(entity), *world.get<Swarm>(entity)});
    }
    add_fluids(scene, world, shown);
    const auto mirror_of = [&](Entity entity) {
        for (; !mirrors.empty() && world.alive(entity); entity = world.parent(entity)) {
            const auto found = std::find(mirrors.begin(), mirrors.end(), entity);
            if (found != mirrors.end()) return static_cast<int>(found - mirrors.begin());
        }
        return -1;
    };

    const std::vector<Entity> atmospheres = shown.with<Atmosphere>();
    if (const std::vector<Entity> found = shown.with<Environment>(); !found.empty()) {
        const Environment& environment = *world.get<Environment>(found.front());
        scene.environment = environment.color * environment.intensity;
        scene.occlusion_radius = environment.occlusion_radius;
        // A calculated sky takes the place of an image.
        if (!environment.image.empty() && atmospheres.empty()) {
            scene.sky = assets.sky(environment.image, environment.sun, errors);
            scene.sky_rotation = environment.rotation;
        }
        if (scene.sky != nullptr && scene.sky->sun) {
            const Sky::Sun& sun = *scene.sky->sun;
            Light light;
            light.color = sun.color * scene.environment;
            light.angle = sun.angle;
            light.shadow_distance = environment.sun_shadow_distance;
            const glm::mat4 turn = glm::rotate(glm::mat4(1.0f), glm::radians(scene.sky_rotation),
                                               glm::vec3(0.0f, 1.0f, 0.0f));
            scene.lights.push_back(
                {light, glm::vec3(0.0f), -glm::vec3(turn * glm::vec4(sun.direction, 0.0f))});
        }
    }

    if (!atmospheres.empty()) {
        if (shown.with<Environment>().empty()) {
            scene.environment = glm::vec3(1.0f);
            scene.occlusion_radius = Environment().occlusion_radius;
        }
        const Entity sky = atmospheres.front();
        scene.set_atmosphere(*world.get<Atmosphere>(sky), world.world_matrix(sky)[3].y);
    }

    for (const Entity entity : shown.with<LightProbes>()) {
        const LightProbes& probes = *world.get<LightProbes>(entity);
        const glm::vec3 center(world.world_matrix(entity)[3]);
        scene.probes.push_back({center, probes.size, probes.spacing, entity_id(entity)});
    }

    if (const std::vector<Entity> found = shown.with<Fog>(); !found.empty()) {
        scene.fog = *world.get<Fog>(found.front());
        scene.fog.height += world.world_matrix(found.front())[3].y;
    }

    scene.materials.emplace_back();
    std::map<std::string, uint32_t> materials = {{"", 0}};
    const auto add_material = [&](const std::string& path) {
        const auto [found, added] =
            materials.try_emplace(path, static_cast<uint32_t>(scene.materials.size()));
        if (added) scene.materials.push_back(assets.material(path, errors));
        return found->second;
    };
    // Models are used once all are loaded, because loading one can move the others in meshes().
    std::map<std::pair<std::string, std::string>, const AssetCache::LoadedModel*> models;
    for (const Entity entity : shown.with<Mesh>()) {
        const Mesh& mesh = *world.get<Mesh>(entity);
        add_material(mesh.material);
        const std::pair source(mesh.source, mesh.rig);
        if (is_builtin_mesh(mesh.source) || models.contains(source)) continue;
        models[source] = assets.model(mesh.source, mesh.rig, errors);
    }
    for (const Entity entity : shown.with<GroundCover>()) {
        const GroundCover& cover = *world.get<GroundCover>(entity);
        add_material(cover.material);
        const std::pair source(cover.source, std::string());
        if (is_builtin_mesh(cover.source) || models.contains(source)) continue;
        models[source] = assets.model(cover.source, "", errors);
    }
    const auto tuft_of = [](const Grass& grass) {
        return GrassTuft{grass.height, grass.width, grass.bend, grass.density};
    };
    for (const Entity entity : shown.with<Grass>())
        assets.grass(tuft_of(*world.get<Grass>(entity)));
    // The list grows while layers are added. Layers of layers are not used.
    for (size_t i = 0, count = scene.materials.size(); i < count; ++i) {
        const std::vector<std::string> layers = scene.materials[i].layers;
        for (size_t k = 0; k < std::min(layers.size(), Material::kMaxLayers); ++k) {
            const uint32_t layer = add_material(layers[k]);
            scene.materials[i].layer_materials[k] = layer;
            scene.materials[i].is_loading |= scene.materials[layer].is_loading;
        }
    }
    scene.meshes = assets.meshes();

    const std::vector<std::string>& builtin = builtin_meshes();
    const glm::vec3 eye(scene.camera_world[3]);
    std::map<const AssetCache::LoadedModel*, uint32_t> model_materials;
    for (const Entity entity : shown.with<Mesh>()) {
        const Mesh& mesh = *world.get<Mesh>(entity);
        // Its files were loaded above all the same, so that showing it later causes no pause.
        if (!mesh.visible) continue;
        const glm::mat4 matrix = world.world_matrix(entity);
        std::shared_ptr<const CopyTiles> copies;
        if (!mesh.copies.empty()) {
            copies = assets.copies(mesh.copies, errors);
            if (copies == nullptr) continue;
        } else {
            const float distance = glm::distance(glm::vec3(matrix[3]), eye);
            if (distance < mesh.min_distance) continue;
            if (mesh.max_distance > 0.0f && distance >= mesh.max_distance) continue;
        }
        uint32_t material = materials.at(mesh.material);
        // Things appear when all of their files are there, and not in gray before.
        if (scene.materials[material].is_loading) continue;
        if (!mesh.parameters.empty() && scene.materials[material].custom) {
            TexturedMaterial own = scene.materials[material];
            NumbersByName parameters = mesh.parameters;
            parameters.insert(own.parameters.begin(), own.parameters.end());
            own.custom_values = own.custom->values(parameters);
            material = static_cast<uint32_t>(scene.materials.size());
            scene.materials.push_back(std::move(own));
        }
        const int mirror = mirror_of(entity);
        const auto add = [&](RenderScene::Instance instance) {
            instance.entity = entity;
            instance.mirror = mirror;
            instance.decals = mesh.decals;
            instance.only_shadow = mesh.only_shadow;
            if (copies == nullptr) {
                scene.instances.push_back(std::move(instance));
                return;
            }
            scene.copies.push_back({matrix, copies, instance.mesh, instance.material,
                                    mesh.casts_shadows, mesh.min_distance, mesh.max_distance,
                                    entity, mesh.decals, mirror, mesh.dissolve, mesh.only_shadow});
        };
        // Bits 0 to 15 count the parts of the mesh. Bit 63 keeps the first entity from being 0.
        uint64_t id = uint64_t{1} << 63 | uint64_t{entity.generation & 0x7FFF} << 48 |
                      uint64_t{entity.index} << 16;
        const auto name = std::find(builtin.begin(), builtin.end(), mesh.source);
        if (name != builtin.end()) {
            add({matrix, static_cast<uint32_t>(name - builtin.begin()), material,
                 mesh.casts_shadows, id});
            continue;
        }
        const AssetCache::LoadedModel* loaded = models.at({mesh.source, mesh.rig});
        if (loaded == nullptr) continue;
        const auto [own_materials, first_use] =
            model_materials.try_emplace(loaded, static_cast<uint32_t>(scene.materials.size()));
        if (first_use) {
            const std::vector<TexturedMaterial>& own = loaded->model.materials;
            scene.materials.insert(scene.materials.end(), own.begin(), own.end());
        }
        uint32_t index = static_cast<uint32_t>(builtin.size()) + loaded->first_mesh;
        if (loaded->model.terrain != nullptr) {
            const auto add_ground = [&](const Copy& copy) {
                scene.grounds.push_back({matrix * copy.matrix(), loaded->model.terrain,
                                         mesh.material.empty() ? own_materials->second : material,
                                         mesh.casts_shadows, copies == nullptr ? id : 0, entity,
                                         mesh.decals, mirror});
            };
            if (copies == nullptr) {
                add_ground(Copy());
            } else {
                copies->for_each(add_ground);
            }
            continue;
        }
        const World::Pose pose = world.pose(entity);
        const World::ShapeWeights animated = world.shapes(entity);
        for (const auto& [shape, weight] : mesh.blend_shapes) {
            if (loaded->shapes.contains(shape)) continue;
            std::vector<std::string> names;
            for (const auto& [known, rest] : loaded->shapes) names.push_back(known);
            errors.push_back({"the mesh \"" + mesh.source + "\" of \"" + world.name(entity) +
                                  "\" has no blend shape \"" + shape + "\"",
                              suggest(shape, names)});
        }
        for (const Model::Part& part : loaded->model.parts) {
            add({matrix, index++,
                 mesh.material.empty() ? own_materials->second + part.material : material,
                 mesh.casts_shadows, id++, part.geometry->skin.empty() ? nullptr : pose,
                 shape_weights(part.geometry->shapes, mesh.blend_shapes, animated.get())});
        }
    }

    // Where something grows on the landscape that its entity is a child of. Null if nowhere.
    const auto places_on_land = [&](Entity entity, int from_layer, const CoverSettings& settings,
                                    const char* name) -> std::shared_ptr<const CopyTiles> {
        const Entity parent = world.parent(entity);
        const Mesh* const land = world.alive(parent) ? world.get<Mesh>(parent) : nullptr;
        if (land == nullptr || !land->visible) return nullptr;
        const auto on = models.find({land->source, land->rig});
        if (on == models.end() || on->second == nullptr || !on->second->model.terrain) {
            return nullptr;
        }
        const TexturedMaterial& ground = scene.materials[materials.at(land->material)];
        const auto layers = static_cast<uint32_t>(ground.layers.size());
        const auto layer = static_cast<uint32_t>(std::max(from_layer, 0));
        if (layer > layers) {
            errors.push_back(Error{"the landscape under a " + std::string(name) + " has no layer " +
                                       std::to_string(layer),
                                   "its material has " + std::to_string(layers) +
                                       " layers. Use 0 to grow everywhere"});
            return nullptr;
        }
        return assets.cover(on->second->model.terrain,
                            layer == 0 ? std::string() : ground.layer_weights,
                            layer == 0 ? 0 : layer - 1, layers, settings, errors);
    };
    for (const Entity entity : shown.with<Grass>()) {
        const Grass& grass = *world.get<Grass>(entity);
        const GrassTuft tuft = tuft_of(grass);
        // Blades differ in size already.
        const CoverSettings settings{tuft.tufts(), 0.9f, 1.1f, grass.max_slope,
                                     static_cast<uint32_t>(grass.seed)};
        const std::shared_ptr<const CopyTiles> places =
            places_on_land(entity, grass.layer, settings, "grass");
        if (places == nullptr) continue;
        const auto material = static_cast<uint32_t>(scene.materials.size());
        scene.materials.push_back(grass_material(
            tuft,
            {grass.clumping, grass.clump_size, grass.wind, grass.wind_direction, grass.color,
             grass.tip_color, grass.dry, grass.dry_color, grass.roughness, grass.translucency},
            grass.max_slope));
        scene.copies.push_back({world.world_matrix(world.parent(entity)), places,
                                static_cast<uint32_t>(builtin.size()) + assets.grass(tuft),
                                material, grass.casts_shadows, 0.0f, grass.distance, entity, false,
                                mirror_of(entity)});
    }
    for (const Entity entity : shown.with<GroundCover>()) {
        const GroundCover& cover = *world.get<GroundCover>(entity);
        const uint32_t material = materials.at(cover.material);
        const CoverSettings settings{cover.density, cover.min_size,
                                     std::max(cover.min_size, cover.max_size), cover.max_slope,
                                     static_cast<uint32_t>(cover.seed)};
        const std::shared_ptr<const CopyTiles> places =
            places_on_land(entity, cover.layer, settings, "ground_cover");
        if (places == nullptr || scene.materials[material].is_loading) continue;
        const auto add = [&](uint32_t mesh, uint32_t with) {
            scene.copies.push_back({world.world_matrix(world.parent(entity)), places, mesh, with,
                                    cover.casts_shadows, 0.0f, cover.distance, entity, false,
                                    mirror_of(entity)});
        };
        const auto name = std::find(builtin.begin(), builtin.end(), cover.source);
        if (name != builtin.end()) {
            add(static_cast<uint32_t>(name - builtin.begin()), material);
            continue;
        }
        const AssetCache::LoadedModel* const loaded = models.at({cover.source, ""});
        if (loaded == nullptr) continue;
        const auto [own_materials, first_use] =
            model_materials.try_emplace(loaded, static_cast<uint32_t>(scene.materials.size()));
        if (first_use) {
            const std::vector<TexturedMaterial>& own = loaded->model.materials;
            scene.materials.insert(scene.materials.end(), own.begin(), own.end());
        }
        uint32_t index = static_cast<uint32_t>(builtin.size()) + loaded->first_mesh;
        for (const Model::Part& part : loaded->model.parts) {
            add(index++, cover.material.empty() ? own_materials->second + part.material : material);
        }
    }

    std::vector<Entity> decals = shown.with<Decal>();
    std::stable_sort(decals.begin(), decals.end(), [&](Entity a, Entity b) {
        return world.get<Decal>(a)->order < world.get<Decal>(b)->order;
    });
    for (const Entity entity : decals) {
        const Decal& decal = *world.get<Decal>(entity);
        if (decal.opacity <= 0.0f) continue;
        const uint32_t material = add_material(decal.material);
        if (scene.materials[material].is_loading) continue;
        scene.decals.push_back({glm::scale(world.world_matrix(entity), decal.size), material,
                                decal.opacity, decal.angle});
    }

    for (const Entity entity : shown.with<Light>()) {
        const Light& light = *world.get<Light>(entity);
        // A light that is off must not cost anything, least of all its shadows.
        if (light.intensity == 0.0f || light.color == glm::vec3(0.0f)) continue;
        const glm::mat4 matrix = world.world_matrix(entity);
        scene.lights.push_back({light, glm::vec3(matrix[3]), -glm::normalize(glm::vec3(matrix[2])),
                                glm::normalize(glm::vec3(matrix[0]))});
    }
    for (SpriteBatch batch : world.sprites()) {
        if (!shown(batch.emitter)) continue;
        for (Sprite& sprite : batch.sprites)
            sprite.position -= sprite.step * (1.0f - world.blend());
        scene.sprites.push_back(std::move(batch));
    }
    std::map<std::string, uint32_t> images = {{"", 0}};
    for (const SpriteBatch& batch : scene.sprites) {
        const auto [image, added] =
            images.try_emplace(batch.image, static_cast<uint32_t>(scene.materials.size()));
        if (added) scene.materials.push_back(assets.image(batch.image, errors));
        scene.sprite_materials.push_back(image->second);
    }
    for (size_t i = 0; i < scene.sprites.size(); ++i) {
        if (scene.materials[scene.sprite_materials[i]].is_loading) scene.sprites[i].sprites.clear();
    }
    return scene;
}

void add_ui(RenderScene& scene, const World& world, AssetCache& assets, Ui& ui, glm::vec2 screen,
            Errors& errors) {
    ui.set_screen(screen);
    std::vector<std::string> ui_images;
    scene.ui = ui.draw(world, ui_images, errors);
    const size_t first = scene.materials.size();
    for (const std::string& path : ui_images) scene.materials.push_back(assets.image(path, errors));
    for (UiQuad& quad : scene.ui) {
        if (quad.kind == UiQuad::kImage) quad.image += static_cast<float>(first);
    }
    std::erase_if(scene.ui, [&](const UiQuad& quad) {
        return quad.kind == UiQuad::kImage &&
               scene.materials[static_cast<size_t>(quad.image)].is_loading;
    });
    scene.glyphs = &ui.atlas();
}

RenderScene extract_all(const World& world, AssetCache& assets, Ui& ui, glm::vec2 screen,
                        Errors& errors) {
    const Entity camera = main_camera(world);
    if (!world.alive(camera)) {
        errors.push_back({"the scene has no camera", "add a camera component to an entity"});
        return {};
    }
    const glm::mat4 place = world.world_matrix(camera);
    RenderScene scene = extract_side(world, assets, PictureSide::kRight, camera, place, errors);
    const Compare* const compare = world.get<Compare>(camera);
    if (compare != nullptr && compare->split > 0.0f) {
        Entity lens = camera;
        if (!compare->left_camera.empty()) lens = world.find(compare->left_camera);
        if (world.get<Camera>(lens) == nullptr) {
            errors.push_back({"compare: there is no camera \"" + compare->left_camera + "\"",
                              "left_camera must be the name of an entity with a camera"});
            return scene;
        }
        auto left = std::make_shared<RenderScene>(
            extract_side(world, assets, PictureSide::kLeft, lens, place, errors));
        left->draws_all = compare->left_draws_all;
        scene.comparison = {*compare, std::move(left)};
    }
    add_ui(scene, world, assets, ui, screen, errors);
    return scene;
}

}  // namespace

RenderScene extract_render_scene(const World& world, AssetCache& assets, Ui& ui, glm::vec2 screen,
                                 Errors& errors) {
    // The first round only starts to load what is missing, so that all of it loads at once.
    while (true) {
        Errors found;
        assets.start();
        RenderScene scene = extract_all(world, assets, ui, screen, found);
        if (assets.finish()) continue;
        scene.streams = !assets.waits();
        errors.insert(errors.end(), found.begin(), found.end());
        return scene;
    }
}

}  // namespace kiln
