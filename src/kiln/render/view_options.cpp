#include "kiln/render/view_options.h"

#include <cmath>
#include <set>

#include "kiln/assets/grass.h"

namespace kiln {
namespace {

// Those of meshes, with their layers. Images in the UI and of particles stay as they are.
std::set<uint32_t> materials_of_meshes(const RenderScene& scene) {
    std::set<uint32_t> found;
    const auto add = [&](uint32_t index) {
        if (!found.insert(index).second) return;
        const TexturedMaterial& material = scene.materials[index];
        for (size_t i = 0; i < std::min(material.layers.size(), Material::kMaxLayers); ++i) {
            found.insert(material.layer_materials[i]);
        }
    };
    for (const RenderScene::Instance& instance : scene.instances) add(instance.material);
    for (const RenderScene::CopiedMesh& copies : scene.copies) add(copies.material);
    for (const RenderScene::Ground& ground : scene.grounds) add(ground.material);
    return found;
}

// Only what the shape of a mesh needs is left. Leaves show the whole card that they are on.
TexturedMaterial plain(const TexturedMaterial& material) {
    // Its blades have no shape without their shader.
    if (material.custom && material.custom->is_grass()) {
        TexturedMaterial made = material;
        make_plain_grass(made);
        return made;
    }
    TexturedMaterial made;
    made.roughness = 0.8f;
    made.double_sided = material.double_sided;
    made.is_loading = material.is_loading;
    // How far a shader of the game may move its vertices is not needed without that shader.
    if (material.transparency == Transparency::kGlass ||
        material.transparency == Transparency::kFade) {
        made.transparency = material.transparency;
        made.opacity = material.opacity;
    }
    // Lamps still glow, but an image would say which part of the mesh does.
    if (!material.textures[TexturedMaterial::kEmissive] && !material.custom) {
        made.emissive = material.emissive;
    }
    return made;
}

// Bright lines on black, so that they can be seen at any time of the day.
void show_wires(RenderScene& scene) {
    for (const uint32_t index : materials_of_meshes(scene)) {
        TexturedMaterial& material = scene.materials[index];
        const bool is_loading = material.is_loading;
        if (material.custom && material.custom->is_grass()) {
            const TexturedMaterial grass = material;
            material = {};
            material.custom = grass.custom;
            material.custom_values = grass.custom_values;
            material.reach = grass.reach;
        } else {
            material = {};
        }
        material.is_loading = is_loading;
        material.base_color = glm::vec3(0.0f);
        material.roughness = 1.0f;
        material.emissive = glm::vec3(0.5f) * std::exp2(-scene.camera.exposure);
    }
    scene.wireframe = true;
    scene.auto_exposure.reset();
    scene.film.reset();
    scene.picture_shader = nullptr;
    scene.camera.bloom = 0.0f;
    scene.camera.f_stop = 0.0f;
    scene.camera.shutter = 0.0f;
    scene.environment = glm::vec3(0.0f);
    scene.sky = nullptr;
    scene.air.reset();
    scene.fog = {};
    scene.fog.density = 0.0f;
    scene.lights.clear();
    scene.probes.clear();
    scene.mirrors.clear();
    scene.waters.clear();
    scene.swarms.clear();
    scene.fluids.clear();
    scene.decals.clear();
    scene.sprites.clear();
    scene.sprite_materials.clear();
}

}  // namespace

void apply_view(RenderScene& scene, const ViewOptions& options) {
    if (options == ViewOptions{}) return;
    if (scene.comparison && scene.comparison->left) {
        auto left = std::make_shared<RenderScene>(*scene.comparison->left);
        apply_view(*left, options);
        scene.comparison->left = std::move(left);
    }
    if (options.wireframe) return show_wires(scene);
    if (!options.shadows) {
        for (RenderScene::LightSource& source : scene.lights) source.light.shadows = false;
    }
    if (!options.ambient_occlusion) scene.occlusion_radius = 0.0f;
    if (!options.bounced_light) scene.probes.clear();
    scene.screen_reflections = options.reflections;
    if (!options.textures) {
        for (const uint32_t index : materials_of_meshes(scene)) {
            scene.materials[index] = plain(scene.materials[index]);
        }
        scene.decals.clear();
    }
}

}  // namespace kiln
