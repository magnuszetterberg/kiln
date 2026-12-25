#include "kiln/render/render_scene.h"

#include <algorithm>
#include <map>

namespace kiln {

RenderScene extract_render_scene(const World& world, const std::filesystem::path& root, Ui& ui,
                                 glm::vec2 screen, Errors& errors) {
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
    std::map<std::string, uint32_t> material_indices = {{"", 0}};
    for (const Entity entity : world.with<Mesh>()) {
        const Mesh& mesh = *world.get<Mesh>(entity);
        const auto& names = builtin_meshes();
        const auto found = std::find(names.begin(), names.end(), mesh.source);
        if (found == names.end()) {
            errors.push_back(
                {"entity \"" + world.name(entity) + "\" uses unknown mesh \"" + mesh.source + "\"",
                 "run `kiln validate`"});
            continue;
        }
        const auto [material, added] = material_indices.try_emplace(
            mesh.material, static_cast<uint32_t>(scene.materials.size()));
        if (added) scene.materials.push_back(load_material(root / mesh.material, errors));
        scene.instances.push_back({world.world_matrix(entity),
                                   static_cast<uint32_t>(found - names.begin()), material->second,
                                   mesh.casts_shadows});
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
