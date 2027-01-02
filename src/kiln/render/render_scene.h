#pragma once

#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <vector>

#include "kiln/assets/air.h"
#include "kiln/assets/asset_cache.h"
#include "kiln/core/result.h"
#include "kiln/scene/project.h"
#include "kiln/scene/world.h"
#include "kiln/ui/ui.h"

namespace kiln {

// Everything the renderer needs from one frame of the world.
struct RenderScene {
    // Whether large images and meshes may appear with less detail at first, so that no frame takes
    // long.
    bool streams = false;
    struct Instance {
        glm::mat4 world{1.0f};
        uint32_t mesh = 0;      // index into builtin_meshes(), continuing into meshes
        uint32_t material = 0;  // index into materials
        bool casts_shadows = true;
        // Tells instances apart across frames, to know how each one moves. 0 if it does not matter.
        uint64_t id = 0;
        // Moves the vertices of a mesh with a skin. May be null.
        World::Pose pose = nullptr;
        // The weight of each blend shape of the mesh. Null if all are 0.
        using ShapeWeights = std::shared_ptr<const std::vector<float>>;
        ShapeWeights shapes = nullptr;
        Entity entity = {};
        bool decals = true;  // whether they can be on it
        int mirror = -1;     // index into mirrors of the one that this is a part of
        bool only_shadow = false;
    };
    // A mesh at many places that stand still.
    struct CopiedMesh {
        glm::mat4 world{1.0f};
        std::shared_ptr<const CopyTiles> places;  // relative to world
        uint32_t mesh = 0;
        uint32_t material = 0;
        bool casts_shadows = true;
        // Only those within these distances from the camera are drawn. 0 is no limit.
        float min_distance = 0.0f;
        float max_distance = 0.0f;
        Entity entity = {};
        bool decals = true;
        int mirror = -1;
        float dissolve = 0.0f;  // around both limits, as a share of them
        bool only_shadow = false;

        bool in_range(glm::vec3 place, glm::vec3 eye) const {
            const float distance = glm::distance(place, eye);
            return distance >= min_distance && (max_distance == 0.0f || distance < max_distance);
        }
    };
    struct Ground {
        glm::mat4 world{1.0f};
        std::shared_ptr<const Terrain> terrain;
        uint32_t material = 0;
        bool casts_shadows = true;
        uint64_t id = 0;
        Entity entity = {};
        bool decals = true;
        int mirror = -1;
    };
    struct LightSource {
        Light light;
        glm::vec3 position{0.0f};
        glm::vec3 direction{0.0f, 0.0f, -1.0f};
        glm::vec3 side{1.0f, 0.0f, 0.0f};  // along the width of an area light
        bool in_sky = false;               // the sun or the moon, which clouds can hide
    };

    // A box filled with light probes.
    struct ProbeVolume {
        glm::vec3 center{0.0f};
        glm::vec3 size{1.0f};
        float spacing = 1.0f;
        uint64_t id = 0;  // of its entity, which tells boxes of the same size apart
        bool operator==(const ProbeVolume&) const = default;
    };

    // Projects a material along -Z onto what is in a box.
    struct DecalPlace {
        glm::mat4 world{1.0f};  // from a box of 1 meter around the origin
        uint32_t material = 0;
        float opacity = 1.0f;
        float angle = 70.0f;
    };

    // Reflects its surroundings as they are right now. One of these is drawn in each frame.
    struct MirrorPlace {
        glm::vec3 position{0.0f};
        float radius = 1.0f;
        int resolution = 256;
    };

    // A sky that is calculated.
    struct Air {
        Atmosphere settings;
        Daylight light;
        float sea_height = 0.0f;  // in the world. The air and the round Earth start from there
    };

    // The middle of a lake or a sea.
    struct WaterPlace {
        glm::mat4 place{1.0f};  // turned around Y only
        Water water;
    };

    struct SwarmPlace {
        glm::mat4 world{1.0f};
        Swarm swarm;
    };

    // A box of flowing water.
    struct FluidPlace {
        glm::vec3 center{0.0f};
        Fluid fluid;
        uint64_t id = 0;  // tells them apart across frames
    };
    struct FluidSourcePlace {
        glm::mat4 place{1.0f};  // without scale
        FluidSource source;
    };
    // What flowing water runs around.
    struct FluidBody {
        glm::mat4 place{1.0f};  // without scale
        glm::vec3 half{0.5f};   // of a box
        float round = 0.0f;     // meters added around the box: a sphere is a box without a size
        bool cylinder = false;
        uint64_t id = 0;
    };

    // Another scene that takes the left side of the picture.
    struct Comparison {
        Compare settings;
        std::shared_ptr<const RenderScene> left;
    };

    // Adds the sky, and its sun and moon to the lights. After the environment is known.
    void set_atmosphere(const Atmosphere& settings, float sea_height = 0.0f);

    Camera camera;
    glm::mat4 camera_world{1.0f};
    std::optional<Film> film;
    std::optional<AutoExposure> auto_exposure;
    // Changes the finished picture. Null without a shader of the game.
    std::shared_ptr<const CustomShader> picture_shader;
    CustomShader::Values picture_values{};
    std::vector<MirrorPlace> mirrors;
    // Changes when the picture has nothing to do with the one before.
    uint64_t cut = 0;
    float frame_seconds = 1.0f / 60.0f;  // since the last picture
    // Light from every direction, multiplied by the sky if there is one.
    glm::vec3 environment{0.0f};
    std::shared_ptr<const Sky> sky;
    float sky_rotation = 0.0f;  // degrees around Y
    float occlusion_radius = 0.0f;
    std::vector<ProbeVolume> probes;
    Fog fog;
    std::vector<WaterPlace> waters;
    std::vector<SwarmPlace> swarms;
    std::vector<FluidPlace> fluids;
    std::vector<FluidSourcePlace> fluid_sources;  // only with fluids
    std::vector<FluidBody> fluid_bodies;
    std::optional<Air> air;  // instead of the sky image
    double time = 0.0;       // in seconds, for waves
    std::optional<Comparison> comparison;
    bool screen_reflections = true;  // if the renderer has them
    bool wireframe = false;          // only the edges of triangles, of all meshes that are solid
    bool draws_all = false;          // also what is hidden, and all triangles of what is far away
    std::vector<Instance> instances;
    std::vector<CopiedMesh> copies;
    std::vector<Ground> grounds;
    std::vector<std::shared_ptr<const Geometry>> meshes;
    std::vector<TexturedMaterial> materials;
    std::vector<LightSource> lights;
    std::vector<DecalPlace> decals;  // from the lowest to the topmost
    // Particles, and the material that has the image of each batch.
    std::vector<SpriteBatch> sprites;
    std::vector<uint32_t> sprite_materials;
    std::vector<UiQuad> ui;
    // Holds the letters used by ui. May be null if there are none.
    const GlyphAtlas* glyphs = nullptr;
};

// Draws the UI for a screen of this size. Fails if there is no camera or a file cannot be loaded.
RenderScene extract_render_scene(const World& world, AssetCache& assets, Ui& ui, glm::vec2 screen,
                                 Errors& errors);

}  // namespace kiln
