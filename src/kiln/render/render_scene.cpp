#include "kiln/render/render_scene.h"

#include <algorithm>
#include <map>

namespace kiln {

RenderScene extract_render_scene(const World& world, AssetCache& assets, Ui& ui, glm::vec2 screen,
                                 Errors& errors) {
    RenderScene scene;
    const std::vector<Entity> cameras = world.with<Camera>();
    if (cameras.empty()) {
        errors.push_back({"the scene has no camera", "add a camera component to an entity"});
        return scene;
    }
    scene.camera = *world.get<Camera>(cameras.front());
    scene.camera_world = world.world_matrix(cameras.front());

    for (const Entity entity : world.with<Environment>()) {
        const Environment& environment = *world.get<Environment>(entity);
        scene.environment += environment.color * environment.intensity;
        scene.occlusion_radius = std::max(scene.occlusion_radius, environment.occlusion_radius);
    }

    scene.materials.emplace_back();
    std::map<std::string, uint32_t> materials = {{"", 0}};
    // Models are used once all are loaded, because loading one can move the others in meshes().
    std::map<std::string, const AssetCache::LoadedModel*> models;
    for (const Entity entity : world.with<Mesh>()) {
        const Mesh& mesh = *world.get<Mesh>(entity);
        const auto [material, added] =
            materials.try_emplace(mesh.material, static_cast<uint32_t>(scene.materials.size()));
        if (added) scene.materials.push_back(assets.material(mesh.material, errors));
        if (is_builtin_mesh(mesh.source) || models.contains(mesh.source)) continue;
        models[mesh.source] = assets.model(mesh.source, errors);
    }
    scene.meshes = assets.meshes();

    const std::vector<std::string>& builtin = builtin_meshes();
    std::map<std::string, uint32_t> model_materials;
    for (const Entity entity : world.with<Mesh>()) {
        const Mesh& mesh = *world.get<Mesh>(entity);
        const glm::mat4 matrix = world.world_matrix(entity);
        const uint32_t material = materials.at(mesh.material);
        const auto name = std::find(builtin.begin(), builtin.end(), mesh.source);
        if (name != builtin.end()) {
            scene.instances.push_back({matrix, static_cast<uint32_t>(name - builtin.begin()),
                                       material, mesh.casts_shadows});
            continue;
        }
        const AssetCache::LoadedModel* loaded = models.at(mesh.source);
        if (loaded == nullptr) continue;
        const auto [own_materials, first_use] =
            model_materials.try_emplace(mesh.source, static_cast<uint32_t>(scene.materials.size()));
        if (first_use) {
            const std::vector<TexturedMaterial>& own = loaded->model.materials;
            scene.materials.insert(scene.materials.end(), own.begin(), own.end());
        }
        uint32_t index = static_cast<uint32_t>(builtin.size()) + loaded->first_mesh;
        for (const Model::Part& part : loaded->model.parts) {
            scene.instances.push_back(
                {matrix, index++,
                 mesh.material.empty() ? own_materials->second + part.material : material,
                 mesh.casts_shadows});
        }
    }

    for (const Entity entity : world.with<Light>()) {
        const glm::mat4 matrix = world.world_matrix(entity);
        scene.lights.push_back({*world.get<Light>(entity), glm::vec3(matrix[3]),
                                -glm::normalize(glm::vec3(matrix[2]))});
    }
    ui.set_screen(screen);
    scene.ui = ui.draw(world);
    scene.glyphs = &ui.atlas();
    return scene;
}

}  // namespace kiln
