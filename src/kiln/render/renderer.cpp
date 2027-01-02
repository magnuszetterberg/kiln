#include "kiln/render/renderer.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <functional>
#include <glm/gtc/matrix_transform.hpp>
#include <map>
#include <memory>
#include <numbers>
#include <span>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "kiln/assets/geometry.h"
#include "kiln/assets/levels.h"
#include "kiln/core/hash.h"
#include "kiln/core/text.h"
#include "kiln/render/compute_pass.h"
#include "kiln/render/copy_store.h"
#include "kiln/render/culling.h"
#include "kiln/render/exposure_meter.h"
#include "kiln/render/fluid_surface.h"
#include "kiln/render/fluids.h"
#include "kiln/render/hidden_culling.h"
#include "kiln/render/image_io.h"
#include "kiln/render/instance_list.h"
#include "kiln/render/lens.h"
#include "kiln/render/light_grid.h"
#include "kiln/render/mesh_store.h"
#include "kiln/render/mirror.h"
#include "kiln/render/post_effects.h"
#include "kiln/render/probes.h"
#include "kiln/render/regions.h"
#include "kiln/render/shaders.h"
#include "kiln/render/shadow_atlas.h"
#include "kiln/render/shadow_tiles.h"
#include "kiln/render/shadows.h"
#include "kiln/render/sky_maps.h"
#include "kiln/render/sky_painter.h"
#include "kiln/render/swarms.h"
#include "kiln/render/texture_store.h"
#include "kiln/render/water.h"

namespace kiln {
namespace {

struct FrameConstants {
    glm::mat4 view_projection;
    glm::vec4 camera_position;
    glm::vec4 environment;
    uint32_t light_count;
    float exposure;
    glm::vec2 target_size;
    glm::vec4 camera_right_occlusion_radius;
    glm::vec4 camera_up_pixel_scale;
    glm::vec4 sky;
    std::array<glm::vec4, ProbeField::kMaxGrids> probe_origin;
    std::array<glm::uvec4, ProbeField::kMaxGrids> probe_counts;
    glm::uvec4 probe_maps;
    glm::mat4 previous_view_projection;
    glm::vec4 jitter;
    glm::vec4 depth_to_distance;
    glm::vec4 output_size_bloom;
    glm::vec4 fog_color_density;
    glm::vec4 fog_shape;
    glm::vec4 lens;
    glm::vec4 film;
    glm::vec4 film_noise;
    glm::vec4 film_shadows;
    glm::vec4 film_highlights;
    glm::vec4 clock;
    CustomShader::Values picture_parameters;
    SkyPainter::Constants sky_painter;
    glm::vec4 mirror;
    glm::vec4 seen;
    glm::vec4 compare_line;
    glm::vec4 water_color;
    glm::vec4 water_light;
    glm::vec4 levels;
};
struct DeformJob {
    uint32_t source;
    uint32_t target;
    uint32_t count;
    uint32_t first_skin = MeshRange::kNone;
    uint32_t first_bind = 0;
    uint32_t first_shape = MeshRange::kNone;
    uint32_t first_weight = 0;
};
// What moves the vertices of an instance. Without anything, they are at rest.
struct Deformation {
    World::Pose pose;
    RenderScene::Instance::ShapeWeights shapes;
    uint32_t mesh = 0;  // the id of its range

    bool operator==(const Deformation& other) const {
        const bool same_shapes =
            shapes == other.shapes ||
            (shapes != nullptr && other.shapes != nullptr && *shapes == *other.shapes);
        return mesh == other.mesh && pose == other.pose && same_shapes;
    }
};
struct GpuMaterial {
    glm::vec4 base_color_metallic;
    glm::vec4 emissive_roughness;
    glm::uvec4 textures;
    glm::vec4 scale;
    glm::vec4 transparency;
    glm::uvec4 layers;
    glm::uvec4 layering;  // see material.glsl
    glm::vec4 finish;
    CustomShader::Values parameters;
};
struct GpuDecal {
    glm::vec4 to_box[3];
    glm::vec4 fade;
    glm::uvec4 material;
};
struct GpuSprite {
    glm::vec4 position_size;
    glm::vec4 color_opacity;
    glm::vec4 motion_glow;
    glm::uvec4 look;
};
struct GpuLight {
    glm::vec4 position_range;
    glm::vec4 direction_type;
    glm::vec4 color;
    glm::vec4 cone;
    glm::vec4 side;
    glm::vec4 shadow;
};

// Stretches the reflection of area lights. See light_surface.glsl.
constexpr glm::vec4 kAreaLightTable[] = {
#include "kiln/render/area_light_table.inc"
};

// The places that pixels look at repeat after this many frames, and by then the picture no longer
// changes visibly.
constexpr uint32_t kJitterCount = 32;

// Room for see-through surfaces. Grows when a frame needs more, up to what every GPU can bind.
constexpr uint32_t kFragmentSize = 16;
constexpr uint32_t kFragmentsPerPixel = 4;
constexpr uint32_t kMaxFragments = (128u << 20) / kFragmentSize;

// How a mesh is drawn. Each combination needs its own pipeline.
enum Layer { kSolid, kCutout, kSeeThrough, kLayerCount };
enum Facing { kFront, kMirrored, kBothSides, kFacingCount };
constexpr size_t kKindCount = size_t{kLayerCount} * kFacingCount;

struct DrawKind {
    Layer layer = kSolid;
    Facing facing = kFront;

    size_t index() const { return static_cast<size_t>(layer) * kFacingCount + facing; }
};

DrawKind draw_kind(const Material& material, const glm::mat4& world) {
    DrawKind kind;
    if (material.transparency == Transparency::kCutout) kind.layer = kCutout;
    if (material.transparency == Transparency::kFade ||
        material.transparency == Transparency::kGlass) {
        kind.layer = kSeeThrough;
    }
    if (glm::determinant(glm::mat3(world)) < 0.0f) kind.facing = kMirrored;
    if (material.double_sided) kind.facing = kBothSides;
    return kind;
}

// See material.glsl.
glm::vec4 surface_finish(const TexturedMaterial& material) {
    if (material.transparency == Transparency::kGlass) {
        return glm::vec4(material.refraction, material.thickness, 0.0f, 0.0f);
    }
    float detail = material.finish_roughness;
    if (material.finish == Finish::kSkin) detail = material.spread;
    if (material.finish == Finish::kLeaf) {
        // Most of what a blade of grass would mirror is behind other blades.
        constexpr float kShineOfGrass = 0.25f;
        detail = material.custom && material.custom->is_grass() ? kShineOfGrass : 1.0f;
    }
    if (material.finish == Finish::kCloth) detail = std::max(detail, 0.15f);
    return glm::vec4(static_cast<float>(material.finish), material.finish_strength, detail,
                     material.finish_tint);
}

bool bends_light(const Material& material) {
    return material.transparency == Transparency::kGlass && material.refraction > 1.0f;
}

void set_facing(nvrhi::RasterState& state, Facing facing) {
    state.cullMode =
        facing == kBothSides ? nvrhi::RasterCullMode::None : nvrhi::RasterCullMode::Back;
    state.frontCounterClockwise = facing != kMirrored;
}

// Indirect draws that follow each other in the buffer.
struct DrawRange {
    uint32_t first = 0;
    uint32_t count = 0;
};

// Draws with the same pipeline.
struct DrawBatch {
    size_t kind = 0;      // see DrawKind::index
    uint32_t shader = 0;  // index into shown_shaders
    DrawRange range;
};

// A structured buffer that grows as needed.
struct GrowingBuffer {
    nvrhi::BufferDesc desc;
    nvrhi::BufferHandle handle;

    // Both return true if the buffer was replaced, so whatever refers to it must be rebuilt.
    bool make_room(nvrhi::IDevice* device, size_t count, size_t size) {
        const uint64_t needed = std::max<size_t>(count, 1) * size;
        if (handle && handle->getDesc().byteSize >= needed) return false;
        desc.byteSize = needed + needed / 2;
        desc.byteSize -= desc.byteSize % size;
        handle = create_buffer(device, desc);
        return true;
    }
    template <typename T>
    bool upload(nvrhi::IDevice* device, nvrhi::ICommandList* commands, const std::vector<T>& data) {
        const bool grown = make_room(device, data.size(), sizeof(T));
        if (!data.empty()) commands->writeBuffer(handle, data.data(), data.size() * sizeof(T));
        return grown;
    }
};

nvrhi::BufferDesc structured_buffer(const char* name, size_t stride) {
    nvrhi::BufferDesc desc;
    desc.debugName = name;
    desc.structStride = static_cast<uint32_t>(stride);
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return desc;
}

struct Pass {
    nvrhi::BindingLayoutHandle layout;
    nvrhi::BindingSetHandle bindings;
    nvrhi::GraphicsPipelineHandle pipeline;
    nvrhi::FramebufferHandle framebuffer;
    // One for each frame that the GPU may still be busy with.
    std::array<nvrhi::TimerQueryHandle, ExposureMeter::kFrames> timers;
    float cpu_ms = 0.0f;
};

enum PassIndex {
    kPrepare,
    kFluid,
    kGbuffer,
    kShadows,
    kSky,
    kProbes,
    kMirror,
    kOcclusion,
    kOcclusionBlur,
    kReflections,
    kShafts,
    kShadowTiles,
    kLighting,
    kSkin,
    kPictureCopy,
    kWater,
    kTransparent,
    kTransparentResolve,
    kParticles,
    kAntialiasing,
    kExposure,
    kLens,
    kBloom,
    kTonemap,
    kUi,
    kSubmit,
    kPassCount
};
constexpr const char* kPassNames[kPassCount] = {
    "prepare",     "fluid",        "gbuffer",
    "shadows",     "sky",          "probes",
    "mirror",      "occlusion",    "occlusion blur",
    "reflections", "light shafts", "shadow tiles",
    "lighting",    "skin",         "picture copy",
    "water",       "transparent",  "transparent resolve",
    "particles",   "antialiasing", "exposure",
    "lens",        "bloom",        "tonemap",
    "ui",          "submit"};

// Passes that are not one draw with fixed inputs and outputs have their own class.
constexpr bool is_drawn_here(int pass) {
    return pass != kPrepare && pass != kFluid && pass != kSubmit && pass != kSky &&
           pass != kProbes && pass != kMirror && pass != kReflections && pass != kShafts &&
           pass != kShadowTiles && pass != kPictureCopy && pass != kWater &&
           pass != kAntialiasing && pass != kExposure && pass != kLens && pass != kBloom;
}

// Evenly spread numbers from 0 to 1 (Halton).
float spread(uint32_t index, uint32_t base) {
    float result = 0.0f;
    float share = 1.0f;
    for (; index > 0; index /= base) {
        share /= static_cast<float>(base);
        result += share * static_cast<float>(index % base);
    }
    return result;
}

template <typename T>
void append_bytes(std::string& bytes, const std::vector<T>& values) {
    bytes.append(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T));
}

template <typename T>
void append_bytes(std::string& bytes, const T& value) {
    bytes.append(reinterpret_cast<const char*>(&value), sizeof(T));
}

// Turns depth from a target with its near plane at 1 into meters. 0 stays, as nothing is there.
Result<Image> in_meters(Result<Image> depth, const std::function<float(float)>& distance) {
    if (!depth.ok()) return depth;
    depth.value().format = nvrhi::Format::R32_FLOAT;
    std::vector<std::byte>& pixels = depth.value().pixels;
    for (size_t offset = 0; offset < pixels.size(); offset += sizeof(float)) {
        float value = 0.0f;
        std::memcpy(&value, &pixels[offset], sizeof(value));
        if (value > 0.0f) value = distance(value);
        std::memcpy(&pixels[offset], &value, sizeof(value));
    }
    return depth;
}

// Leaves only the roughness in the last channel, see roughness.glsl.
Result<Image> without_first_errors(Result<Image> normal) {
    if (!normal.ok()) return normal;
    std::vector<std::byte>& pixels = normal.value().pixels;
    constexpr size_t kPixel = 4 * sizeof(int16_t);
    for (size_t offset = kPixel - sizeof(int16_t); offset < pixels.size(); offset += kPixel) {
        int16_t value = 0;
        std::memcpy(&value, &pixels[offset], sizeof(value));
        value = static_cast<int16_t>(static_cast<float>(value & 2047) / 2047.0f * 32767.0f);
        std::memcpy(&pixels[offset], &value, sizeof(value));
    }
    return normal;
}

// The nearest one that the camera can see, or -1.
int nearest_mirror(const RenderScene& scene, const CullView& eye) {
    int nearest = -1;
    float distance = INFINITY;
    for (size_t i = 0; i < scene.mirrors.size(); ++i) {
        const RenderScene::MirrorPlace& mirror = scene.mirrors[i];
        const float away = glm::distance(mirror.position, eye.eye);
        if (away >= distance || !can_see(eye, {mirror.position, mirror.radius})) continue;
        nearest = static_cast<int>(i);
        distance = away;
    }
    return nearest;
}

// How large something far behind the focus looks: the radius of a disk, as a share of the height of
// the picture. The film is 24 mm high.
float far_blur(const Camera& camera) {
    if (camera.f_stop <= 0.0f) return 0.0f;
    constexpr float kFilmHeight = 0.024f;
    const float focal_length = 0.5f * kFilmHeight / std::tan(glm::radians(camera.fov) * 0.5f);
    const float gap = std::max(camera.focus - focal_length, focal_length);
    return 0.5f * focal_length / camera.f_stop * focal_length / gap / kFilmHeight;
}

float perspective_distance(float depth, float near_plane, float far_plane) {
    return near_plane * far_plane / (near_plane + depth * (far_plane - near_plane));
}

// Whether light probes have to follow what a light does. What it shines on can look so small from
// all of them that its bounces are too weak to see.
bool matters_to(const std::vector<RenderScene::ProbeVolume>& volumes,
                const RenderScene::LightSource& source) {
    constexpr float kSmallest = 0.12f;  // reach by distance
    if (source.light.type == LightType::kDirectional) return true;
    return std::any_of(volumes.begin(), volumes.end(), [&](const auto& volume) {
        const glm::vec3 nearest = glm::clamp(source.position, volume.center - volume.size * 0.5f,
                                             volume.center + volume.size * 0.5f);
        return source.light.range > kSmallest * glm::distance(source.position, nearest);
    });
}

// Around a mesh that bones or blend shapes move. Bones can carry it far away from where it is at
// rest, such as a body that falls down stairs. Each vertex is somewhere between the places to which
// its bones would bring it, so the box around those has it too.
Bounds deformed_bounds(const RenderScene::Instance& instance, const Bounds& rest,
                       const std::vector<BoneBounds>& bones) {
    // Blend shapes move vertices before bones do, and nobody knows how far.
    const bool has_shapes = instance.pose == nullptr || instance.shapes != nullptr;
    const float more = has_shapes ? glm::length(rest.high - rest.low) * 0.5f : 0.0f;
    if (instance.pose == nullptr || bones.empty()) return {rest.low - more, rest.high + more};
    Bounds all{glm::vec3(INFINITY), glm::vec3(-INFINITY)};
    for (const auto& [bind, box] : bones) {
        // A file that has just changed can have more bones than the pose.
        if (bind >= instance.pose->size()) continue;
        const Bounds moved =
            extent_of({box.low - more, box.high + more}, (*instance.pose)[bind], 0.0f).bounds;
        all = {glm::min(all.low, moved.low), glm::max(all.high, moved.high)};
    }
    return all.low.x <= all.high.x ? all : rest;
}

// A sphere around a box.
Sphere sphere_of(const Bounds& box) {
    return {(box.low + box.high) * 0.5f, glm::distance(box.low, box.high) * 0.5f};
}

// Shadow maps, light probes, and what tells copies apart are made in the first frames, some of it
// after the images. Until then, nobody knows how much memory is left.
constexpr uint64_t kFirstFrames = 16;

// The rest is for pictures, shadow maps, images of materials, and meshes on their way to another
// place.
uint64_t room_for_meshes(const GpuDevice& gpu) {
    const uint64_t budget = gpu.memory_budget();
    return budget > 0 ? budget / 100 * 45 : UINT64_MAX;
}

}  // namespace

struct Renderer::Impl {
    Impl(GpuDevice& gpu_device, glm::uvec2 whole_screen, const PictureArea& picture,
         const RendererOptions& renderer_options)
        : gpu(gpu_device),
          rhi(gpu_device.rhi()),
          options(renderer_options),
          screen(whole_screen),
          corner(picture.corner),
          width(scaled(picture.size.x)),
          height(scaled(picture.size.y)),
          output_width(picture.size.x),
          output_height(picture.size.y),
          meshes(rhi, renderer_options.meshes_limit > 0 ? renderer_options.meshes_limit
                                                        : room_for_meshes(gpu_device)),
          copies(rhi, renderer_options.copies_limit),
          sky_maps(rhi),
          sky_painter(rhi, width, height),
          bloom(rhi, output_width, output_height),
          lens(rhi, output_width, output_height),
          meter(rhi) {
        // Small shadow maps divide a large one evenly.
        constexpr int kSmallest = 1 << (kShadowSizes - 1);
        options.shadow_resolution = std::max(options.shadow_resolution / kSmallest, 1) * kSmallest;
    }

    uint32_t scaled(uint32_t size) const {
        const float exact = static_cast<float>(size) * std::clamp(options.render_scale, 0.1f, 1.0f);
        return std::max(static_cast<uint32_t>(std::lround(exact)), 1u);
    }

    nvrhi::TextureHandle make_target(const char* name, nvrhi::Format format) const;
    nvrhi::TextureHandle make_target(const char* name, nvrhi::Format format, uint32_t target_width,
                                     uint32_t target_height) const;
    nvrhi::ShaderHandle make_shader(const ShaderCode& code, nvrhi::ShaderType type) const;
    nvrhi::TextureHandle make_glyph_texture(uint32_t rows) const;
    void make_texture_table();
    uint64_t room_for_images();
    void make_targets();
    // Runs work that sends much to the GPU in its own list of commands, before this frame. The
    // memory for that is only needed until the GPU is done.
    void send_apart(const std::function<void(nvrhi::ICommandList*)>& work);
    // Returns true if the buffer was replaced.
    bool upload_heights(const RenderScene& scene);
    // Returns true if a buffer was replaced.
    bool upload_meshes(const RenderScene& scene);
    void run_deform(const std::vector<DeformJob>& jobs, const std::vector<glm::mat4>& binds,
                    const std::vector<float>& weights);
    // A blend shape that has just gone back to rest also counts, to know how the vertices moved.
    bool is_deformed(const RenderScene::Instance& instance) const {
        if (instance.pose != nullptr || instance.shapes != nullptr) return true;
        const auto before = previous_deformations.find(instance.id);
        return before != previous_deformations.end() && before->second.shapes != nullptr;
    }
    void make_passes();
    void make_rich();
    void make_glass();
    // Pipelines with the shader of a game, given as an index into shown_shaders. Made when they are
    // first needed.
    nvrhi::IGraphicsPipeline* pipeline(size_t kind, uint32_t shader);
    void draw_wires();
    nvrhi::IGraphicsPipeline* shadow_pipeline(bool solid, uint32_t shader);
    nvrhi::IGraphicsPipeline* glass_pipeline(Facing facing, uint32_t shader);
    nvrhi::IGraphicsPipeline* picture_pipeline();
    nvrhi::GraphicsPipelineHandle make_custom(nvrhi::GraphicsPipelineDesc desc, PassIndex pass,
                                              const std::vector<uint32_t>* vertex,
                                              const std::vector<uint32_t>* pixel);
    void bind();
    FrameConstants frame_constants(const RenderScene& scene);
    void choose_probes(const RenderScene& scene);
    void upload_scene(const RenderScene& scene, bool sky_changed);
    void make_shadow_maps(uint32_t count);
    void make_fragment_buffers(uint32_t count);
    void read_fragment_count();
    void draw_range(DrawRange range);
    void draw_probes();
    void draw_shadows();
    void paint_sky();
    void adapt_exposure_to(const RenderScene& scene);
    void draw_meshes();
    void draw_transparent();
    void draw_glass_back();
    bool shows_water() const { return water && water->shown(); }
    bool shows_fluids() const { return fluids && !fluids->volumes().empty(); }
    bool has_transparent() const {
        return !camera_draws.empty() && camera_draws.back().kind >= DrawKind{kSeeThrough}.index();
    }
    // The next picture is not mixed with those before.
    void start_over() {
        first_frame = frame_number;
        previous_worlds.clear();
        previous_deformations.clear();
        casters_before.clear();
        meter.forget();
        auto_exposure.reset();
    }
    // Forgets even more, and does a lot in each frame until the picture is settled.
    void begin_still() {
        start_over();
        shadow_atlas->clear();
        still_frames = 0;
        hurry = true;
    }
    void draw_fullscreen(PassIndex index);
    // The part of a target of this size that is seen.
    nvrhi::Rect seen_area(uint32_t across, uint32_t down) const {
        const float whole = static_cast<float>(across);
        return {static_cast<int>(std::floor(seen_part.x * whole)),
                static_cast<int>(std::ceil(seen_part.y * whole)), 0, static_cast<int>(down)};
    }
    void upload_glyphs(const GlyphAtlas& atlas);
    void draw_quads(PassIndex index, uint32_t count);
    nvrhi::GraphicsState pass_state(PassIndex index) const;

    GpuDevice& gpu;
    nvrhi::IDevice* rhi;
    RendererOptions options;
    // Of everything that is shown, and where the picture is in it.
    glm::uvec2 screen;
    glm::uvec2 corner;
    // Of the scene, and of the finished picture.
    uint32_t width;
    uint32_t height;
    uint32_t output_width;
    uint32_t output_height;
    nvrhi::CommandListHandle commands;

    nvrhi::TextureHandle albedo;
    nvrhi::TextureHandle normal;
    nvrhi::TextureHandle surface_normal;
    nvrhi::TextureHandle depth;
    nvrhi::TextureHandle raw_occlusion;
    nvrhi::TextureHandle occlusion;
    // See occlusion_blur.frag: from this frame, and from the one before.
    nvrhi::TextureHandle occlusion_history;
    nvrhi::TextureHandle old_occlusion_history;
    nvrhi::TextureHandle velocity;
    nvrhi::TextureHandle hdr;
    nvrhi::TextureHandle final;

    nvrhi::BufferHandle frame_buffer;
    MeshStore meshes;
    std::optional<TextureStore> textures;
    uint64_t other_memory = 0;  // that the GPU uses for anything but these
    uint64_t budget = 0;        // 0 if unknown
    nvrhi::SamplerHandle material_sampler;
    nvrhi::SamplerHandle picture_sampler;  // does not repeat the image
    uint64_t frame_number = 0;
    // Signaled when the GPU finishes a frame. The CPU never gets further ahead than this many.
    std::array<nvrhi::EventQueryHandle, ExposureMeter::kFrames> frames_in_flight;
    struct Uploads {
        nvrhi::CommandListHandle commands;
        uint64_t frame = 0;
    };
    std::deque<Uploads> uploads;
    GrowingBuffer poses{structured_buffer("poses", sizeof(glm::mat4)), {}};
    GrowingBuffer shape_weights{structured_buffer("shape weights", sizeof(float)), {}};
    ComputePass deform;
    // By instance id, to know where the vertices were in the last frame.
    std::unordered_map<uint64_t, Deformation> previous_deformations;  // without those at rest
    // The landscapes on the GPU, and where each starts in the heights.
    std::vector<std::shared_ptr<const Terrain>> uploaded_terrains;
    std::vector<uint32_t> terrain_starts;
    nvrhi::BufferHandle heights;
    InstanceList known;  // as in the buffer of instances
    CopyStore copies;
    // The copies in the shadow maps that only probes use, by light and number of the map. Looking
    // for them takes long, and the map is drawn again whenever something moves.
    struct CopiesInMap {
        uint64_t scene_version = 0;
        glm::mat4 view_projection{0.0f};
        struct Field {
            bool is_known = false;
            std::vector<CopyStore::Part> parts;
            std::vector<CopyStore::Shown> copies;
        };
        std::vector<Field> fields;
    };
    std::map<std::pair<size_t, int>, CopiesInMap> copies_in_maps;
    // The copies that light probes see, which only change with the scene.
    struct NearProbes {
        uint64_t scene_version = 0;
        std::vector<RenderScene::ProbeVolume> volumes;
        uint64_t looks = 0;  // of the materials of all copies near probes
        struct Field {
            std::vector<CopyStore::Part> parts;
            SurroundingDraws::Copies copies;
        };
        std::vector<Field> fields;
        std::shared_ptr<const ProbeField::Things> things;
    };
    std::optional<NearProbes> near_probes;
    // Those of the scene that are in use.
    std::vector<RenderScene::ProbeVolume> probe_volumes;
    bool said_boxes_wait = false;
    GrowingBuffer instances{structured_buffer("instances", sizeof(GpuInstance)), {}};
    GrowingBuffer visible{structured_buffer("visible", sizeof(uint32_t)), {}};
    GrowingBuffer materials{structured_buffer("materials", sizeof(GpuMaterial)), {}};
    GrowingBuffer lights{structured_buffer("lights", sizeof(GpuLight)), {}};
    GrowingBuffer decals{structured_buffer("decals", sizeof(GpuDecal)), {}};
    GrowingBuffer decal_sets{structured_buffer("decal sets", sizeof(uint32_t)), {}};
    uint32_t decal_count = 0;
    GrowingBuffer light_sets{structured_buffer("light sets", sizeof(uint32_t)), {}};
    GrowingBuffer area_light_table{structured_buffer("area light table", sizeof(glm::vec4)), {}};
    GrowingBuffer shadow_views{structured_buffer("shadow views", sizeof(ShadowView)), {}};
    nvrhi::TextureHandle shadow_maps;
    std::vector<nvrhi::FramebufferHandle> shadow_framebuffers;  // one per layer
    nvrhi::SamplerHandle shadow_sampler;
    SkyMaps sky_maps;
    SkyPainter sky_painter;
    SkyPainter::Constants air;
    bool new_sky = false;  // the maps have nothing of it yet
    // To show only the edges of triangles. Null until needed.
    nvrhi::GraphicsPipelineHandle wire_shapes;
    nvrhi::GraphicsPipelineHandle wires;
    bool shows_wires = false;
    // Null if turned off.
    std::unique_ptr<TemporalFilter> temporal;
    std::unique_ptr<SmallDepth> small_depth;
    std::unique_ptr<ScreenReflections> reflections;
    nvrhi::TextureHandle no_reflections;  // black
    Bloom bloom;
    Lens lens;
    ExposureMeter meter;
    std::optional<float> auto_exposure;  // that the camera is used to now
    bool lens_focus = false;
    bool lens_motion = false;
    std::unique_ptr<LiveMirror> mirror;
    std::unique_ptr<Swarms> swarms;  // made when a scene has one
    std::unique_ptr<Fluids> fluids;  // the same
    std::unique_ptr<FluidSurface> fluid_surface;
    int shown_mirror = -1;  // index into the mirrors of the scene
    std::unique_ptr<LightShafts> shafts;
    std::unique_ptr<ShadowTiles> shadow_tiles;
    bool has_shafts = false;
    uint64_t cut = 0;
    // Draws the left side of a scene that is compared with another one, as if it were alone.
    std::unique_ptr<Renderer> left;
    bool left_is_new = false;
    uint64_t left_drawn = 0;  // how many frames there were when it was last used
    bool shows_left = false;
    glm::vec2 seen_part{0.0f, 1.0f};  // from and to, as shares of the width
    float gpu_ms = 0.0f;              // of a few frames ago
    float bloom_strength = 0.0f;
    std::unordered_map<uint64_t, glm::mat4> previous_worlds;  // by instance id
    glm::mat4 previous_view_projection{1.0f};
    uint64_t first_frame = 0;   // since start_over
    uint32_t still_frames = 0;  // since something was last missing
    bool hurry = false;         // frames may take long
    std::unique_ptr<ProbeField> probes;
    std::vector<ShadowView> shown_shadows;  // of the last frame
    std::vector<ShadowAtlas::Tile> shown_shadow_tiles;
    GrowingBuffer draws;
    GrowingBuffer sprites{structured_buffer("particles", sizeof(GpuSprite)), {}};
    uint32_t sprite_count = 0;
    GrowingBuffer quads{structured_buffer("ui", sizeof(UiQuad)), {}};
    nvrhi::TextureHandle glyphs;
    uint64_t glyph_version = 0;  // of the uploaded atlas, plus one; 0 before the first upload
    uint32_t quad_count = 0;

    // Every see-through surface at every pixel. Must match fragments.glsl.
    nvrhi::BufferHandle fragment_heads;
    nvrhi::BufferHandle fragments;
    // How many each of the last frames had. Null for frames without any.
    std::array<nvrhi::BufferHandle, 3> fragment_counts;

    Pass passes[kPassCount];
    std::array<nvrhi::GraphicsPipelineHandle, kKindCount> pipelines;
    nvrhi::GraphicsPipelineHandle shadow_cutout_pipeline;
    nvrhi::GraphicsPipelineHandle shadow_clear_pipeline;  // for a part of a layer
    nvrhi::GraphicsPipelineHandle area_lighting_pipeline;
    bool has_area_lights = false;
    // For scenes in which a material has a finish. Made when the first one is seen.
    struct Rich {
        nvrhi::TextureHandle finish;
        nvrhi::TextureHandle skin_light;
        nvrhi::FramebufferHandle gbuffer;
        nvrhi::FramebufferHandle lighting;
        std::array<nvrhi::GraphicsPipelineHandle, kKindCount> pipelines;
        nvrhi::GraphicsPipelineHandle lighting_pipeline;
    };
    std::optional<Rich> rich;
    bool is_rich = false;  // in this frame
    bool has_skin = false;
    std::unique_ptr<PictureCopy> picture_copy;  // made when something needs it
    // The far side of glass that bends light. Made when the first one is seen.
    struct Glass {
        nvrhi::TextureHandle back;
        nvrhi::TextureHandle back_depth;
        nvrhi::FramebufferHandle framebuffer;
        std::array<nvrhi::GraphicsPipelineHandle, kFacingCount> pipelines;
    };
    std::optional<Glass> glass;
    bool shows_glass = false;          // in this frame, and only if it bends light
    std::unique_ptr<WaterPass> water;  // made when something needs it
    // What Kiln's own pipelines are made of, to put the shaders of games into them.
    nvrhi::GraphicsPipelineDesc pipeline_descs[kPassCount];
    struct CustomPipelines {
        std::array<nvrhi::GraphicsPipelineHandle, kKindCount> meshes;
        std::array<nvrhi::GraphicsPipelineHandle, kKindCount> rich_meshes;
        std::array<nvrhi::GraphicsPipelineHandle, 2> shadows;  // solid, and all others
        std::array<nvrhi::GraphicsPipelineHandle, kFacingCount> glass_backs;
        nvrhi::GraphicsPipelineHandle picture;
        // Only for grass, which has no shape of its own.
        nvrhi::GraphicsPipelineHandle wire_shapes;
        nvrhi::GraphicsPipelineHandle wires;
    };
    std::map<std::shared_ptr<const CustomShader>, CustomPipelines> custom_pipelines;
    // Those that the current frame uses. The first one is null.
    std::vector<std::shared_ptr<const CustomShader>> shown_shaders;
    std::shared_ptr<const CustomShader> picture_shader;
    float last_time = 0.0f;
    std::vector<DrawBatch> camera_draws;  // solid ones first, and see-through ones last
    std::unique_ptr<HiddenCulling> hidden_culling;
    // Where the draws of what is only found to be visible in the middle of a frame start. 0 if
    // nothing is left out, so that all draws are ready before the frame.
    uint32_t late_draws = 0;
    HiddenCulling::View culling_view;
    HiddenCulling::Shown shown_meshes;
    // For each shadow map that has changed. The kind is 0 for solid meshes, and 1 for everything
    // else.
    struct ShadowDraw {
        uint32_t view;
        std::vector<DrawBatch> batches;
        std::vector<DrawBatch> moving = {};   // these come after a copy of the others is made
        std::vector<DrawBatch> swaying = {};  // copies of meshes, between the two
        ShadowAtlas::Refresh refresh = {};
    };
    std::vector<ShadowDraw> shadow_draws;
    std::optional<ShadowAtlas> shadow_atlas;
    // For each layer of the shadow maps, a copy without what moves, or null as long as none is
    // needed.
    std::vector<nvrhi::TextureHandle> kept_shadows;
    // The same with copies of meshes that sway, if other things move too.
    std::vector<nvrhi::TextureHandle> kept_swaying_shadows;
    struct Caster {
        uint64_t look = 0;
        glm::mat4 world{1.0f};
        std::optional<uint64_t> moved;  // in which frame
        uint64_t seen = 0;
    };
    std::unordered_map<uint64_t, Caster> casters_before;
    // What the shaders of games can follow.
    struct Followed {
        glm::vec3 place{0.0f};
        uint64_t moved = 0;  // in which frame
    };
    Followed followed_sun;
    Followed followed_camera;
    bool shadows_wait = false;  // whether some map is not up to date
    Camera camera;
};

nvrhi::TextureHandle Renderer::Impl::make_target(const char* name, nvrhi::Format format) const {
    return make_target(name, format, width, height);
}

nvrhi::TextureHandle Renderer::Impl::make_target(const char* name, nvrhi::Format format,
                                                 uint32_t target_width,
                                                 uint32_t target_height) const {
    nvrhi::TextureDesc desc;
    desc.width = target_width;
    desc.height = target_height;
    desc.format = format;
    desc.isRenderTarget = true;
    desc.debugName = name;
    desc.initialState = format == nvrhi::Format::D32 ? nvrhi::ResourceStates::DepthWrite
                                                     : nvrhi::ResourceStates::RenderTarget;
    desc.keepInitialState = true;
    return create_texture(rhi, desc);
}

nvrhi::ShaderHandle Renderer::Impl::make_shader(const ShaderCode& code,
                                                nvrhi::ShaderType type) const {
    nvrhi::ShaderDesc desc;
    desc.shaderType = type;
    desc.debugName = code.name;
    return rhi->createShader(desc, code.words, code.size);
}

nvrhi::TextureHandle Renderer::Impl::make_glyph_texture(uint32_t rows) const {
    nvrhi::TextureDesc desc;
    desc.width = GlyphAtlas::kWidth;
    desc.height = rows;
    desc.format = nvrhi::Format::R8_UNORM;
    desc.debugName = "glyphs";
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return create_texture(rhi, desc);
}

void Renderer::Impl::make_fragment_buffers(uint32_t count) {
    nvrhi::BufferDesc desc = structured_buffer("fragment heads", sizeof(uint32_t));
    desc.canHaveUAVs = true;
    if (!fragment_heads) {
        desc.byteSize = (size_t{width} * height + 1) * sizeof(uint32_t);
        fragment_heads = create_buffer(rhi, desc);
    }
    desc.debugName = "fragments";
    desc.structStride = kFragmentSize;
    desc.byteSize = size_t{count} * kFragmentSize;
    fragments = create_buffer(rhi, desc);
}

// If the oldest frame in flight ran out of room, makes more.
void Renderer::Impl::read_fragment_count() {
    const nvrhi::BufferHandle counter =
        std::exchange(fragment_counts[frame_number % fragment_counts.size()], nullptr);
    if (!counter) return;
    const void* mapped = rhi->mapBuffer(counter, nvrhi::CpuAccessMode::Read);
    if (mapped == nullptr) return;
    uint32_t count = 0;
    std::memcpy(&count, mapped, sizeof(count));
    rhi->unmapBuffer(counter);
    const uint32_t capacity = static_cast<uint32_t>(fragments->getDesc().byteSize / kFragmentSize);
    if (count < capacity || capacity == kMaxFragments) return;
    make_fragment_buffers(
        static_cast<uint32_t>(std::min<uint64_t>(uint64_t{count} * 3 / 2, kMaxFragments)));
}

void Renderer::Impl::make_shadow_maps(uint32_t count) {
    nvrhi::TextureDesc desc;
    desc.dimension = nvrhi::TextureDimension::Texture2DArray;
    desc.width = static_cast<uint32_t>(options.shadow_resolution);
    desc.height = desc.width;
    desc.arraySize = count;
    desc.format = nvrhi::Format::D32;
    desc.isRenderTarget = true;
    desc.debugName = "shadow maps";
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    shadow_maps = create_texture(rhi, desc);
    kept_shadows.assign(count, nullptr);
    kept_swaying_shadows.assign(count, nullptr);
    shadow_framebuffers.clear();
    for (uint32_t layer = 0; layer < count; ++layer) {
        shadow_framebuffers.push_back(
            rhi->createFramebuffer(nvrhi::FramebufferDesc().setDepthAttachment(
                shadow_maps, nvrhi::TextureSubresourceSet(0, 1, layer, 1))));
    }
}

void Renderer::Impl::make_targets() {
    shadow_atlas.emplace(static_cast<uint32_t>(options.shadow_resolution));
    make_shadow_maps(1);
    using LayoutItem = nvrhi::BindingLayoutItem;
    deform = ComputePass(
        rhi, shaders::deform_comp(),
        {LayoutItem::StructuredBuffer_UAV(0), LayoutItem::StructuredBuffer_SRV(0),
         LayoutItem::StructuredBuffer_SRV(1), LayoutItem::StructuredBuffer_SRV(2),
         LayoutItem::StructuredBuffer_SRV(3), LayoutItem::PushConstants(0, sizeof(DeformJob))});
    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
    sampler.reductionType = nvrhi::SamplerReductionType::Comparison;
    shadow_sampler = rhi->createSampler(sampler);
    glyphs = make_glyph_texture(1);
    make_fragment_buffers(1);
    albedo = make_target("albedo", nvrhi::Format::SRGBA8_UNORM);
    normal = make_target("normal", nvrhi::Format::RGBA16_SNORM);
    surface_normal = make_target("surface normal", nvrhi::Format::RG16_SNORM);
    depth = make_target("depth", nvrhi::Format::D32);
    raw_occlusion = make_target("raw occlusion", nvrhi::Format::RGBA8_UNORM);
    occlusion = make_target("occlusion", nvrhi::Format::RGBA8_UNORM);
    occlusion_history = make_target("occlusion history", nvrhi::Format::RGBA16_FLOAT);
    old_occlusion_history = make_target("old occlusion history", nvrhi::Format::RGBA16_FLOAT);
    velocity = make_target("velocity", nvrhi::Format::RG16_FLOAT);
    hdr = make_target("hdr", nvrhi::Format::RGBA16_FLOAT);
    final = make_target("final", nvrhi::Format::SRGBA8_UNORM, screen.x, screen.y);
    small_depth = std::make_unique<SmallDepth>(rhi, width, height);
    no_reflections = make_storage_texture(rhi, "no reflections", nvrhi::Format::RGBA16_FLOAT, 1, 1);
    if (!options.antialiasing) return;
    temporal = std::make_unique<TemporalFilter>(rhi, output_width, output_height);
    if (options.reflections) {
        reflections = std::make_unique<ScreenReflections>(rhi, width, height);
    }
}

void Renderer::Impl::make_texture_table() {
    textures.emplace(rhi);
    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
    sampler.maxAnisotropy = 8.0f;
    // Frames that are added up can show more detail than one frame.
    const float scale = static_cast<float>(width) / static_cast<float>(output_width);
    sampler.mipBias = options.antialiasing ? std::log2(scale) - 0.5f : 0.0f;
    material_sampler = rhi->createSampler(sampler);
    picture_sampler =
        rhi->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(
            nvrhi::SamplerAddressMode::Clamp));
}

uint64_t Renderer::Impl::room_for_images() {
    if (options.images_limit > 0) return options.images_limit;
    // Asking takes the driver some time.
    if (frame_number < kFirstFrames || frame_number % 16 == 0) {
        budget = gpu.memory_budget();
        const uint64_t used = gpu.used_memory();
        other_memory = used - std::min(used, textures->bytes_on_gpu());
    }
    if (budget == 0) return UINT64_MAX;
    // The rest is for what comes suddenly, such as more shadow maps, and for other programs.
    const uint64_t safe = budget / 100 * (frame_number < kFirstFrames ? 65 : 85);
    return safe - std::min(safe, other_memory);
}

void Renderer::Impl::send_apart(const std::function<void(nvrhi::ICommandList*)>& work) {
    const nvrhi::CommandListHandle list = rhi->createCommandList();
    list->open();
    work(list);
    list->close();
    rhi->executeCommandList(list);
    uploads.push_back({list, frame_number});
}

bool Renderer::Impl::upload_heights(const RenderScene& scene) {
    std::vector<std::shared_ptr<const Terrain>> wanted;
    const auto want = [&](const std::shared_ptr<const Terrain>& terrain) {
        if (std::find(wanted.begin(), wanted.end(), terrain) == wanted.end()) {
            wanted.push_back(terrain);
        }
    };
    for (const RenderScene::Ground& ground : scene.grounds) want(ground.terrain);
    for (const RenderScene::CopiedMesh& copied : scene.copies) {
        if (const Cover* cover = copied.places->cover()) want(cover->terrain);
    }
    // One that is not shown for a moment stays.
    const bool known_all = std::all_of(wanted.begin(), wanted.end(), [&](const auto& terrain) {
        return std::find(uploaded_terrains.begin(), uploaded_terrains.end(), terrain) !=
               uploaded_terrains.end();
    });
    if (heights && known_all) return false;
    // See geometry.glsl.
    constexpr uint32_t kHeader = 4;
    uint32_t words = 0;
    terrain_starts.clear();
    for (const auto& terrain : wanted) {
        terrain_starts.push_back(words);
        words += kHeader + static_cast<uint32_t>((terrain->heights.size() + 1) / 2);
    }
    nvrhi::BufferDesc desc = structured_buffer("heights", sizeof(uint32_t));
    desc.byteSize = std::max<uint64_t>(words, 1) * sizeof(uint32_t);
    heights = create_buffer(rhi, desc);
    uploaded_terrains = std::move(wanted);
    if (words == 0) return true;
    std::vector<uint32_t> all(words);
    for (size_t i = 0; i < uploaded_terrains.size(); ++i) {
        const Terrain& terrain = *uploaded_terrains[i];
        uint32_t* const start = all.data() + terrain_starts[i];
        start[0] = terrain.points;
        std::memcpy(start + 1, &terrain.size, sizeof(terrain.size));
        std::memcpy(start + kHeader, terrain.heights.data(),
                    terrain.heights.size() * sizeof(uint16_t));
    }
    send_apart([&](nvrhi::ICommandList* list) {
        list->writeBuffer(heights, all.data(), all.size() * sizeof(uint32_t));
    });
    return true;
}

bool Renderer::Impl::upload_meshes(const RenderScene& scene) {
    meshes.set_meshes(scene.meshes);
    const size_t builtin = builtin_meshes().size();
    MeshStore::Needs needs;
    needs.hurry = hurry || !scene.streams;
    needs.allowed_error = scene.draws_all ? 0.0f : options.level_error;
    for (const RenderScene::Instance& instance : scene.instances) {
        if (!is_deformed(instance)) continue;
        // For this frame and the last one.
        needs.room += 2 * meshes.vertex_count(instance.mesh);
    }
    if (meshes.streams()) {
        needs.pixel_sizes.assign(scene.meshes.size(), INFINITY);
        const glm::vec3 eye(scene.camera_world[3]);
        const float at_one_meter =
            2.0f * std::tan(glm::radians(scene.camera.fov) * 0.5f) / static_cast<float>(height);
        for (const RenderScene::Instance& instance : scene.instances) {
            if (instance.mesh < builtin) continue;
            float& size = needs.pixel_sizes[instance.mesh - builtin];
            const TexturedMaterial& material = scene.materials[instance.material];
            if (is_deformed(instance) || bends_light(material)) {
                size = 0.0f;
            } else {
                const Extent extent =
                    extent_of(meshes.bounds(instance.mesh), instance.world, material.reach);
                const float away = glm::distance(extent.sphere.center, eye) - extent.sphere.radius;
                size = std::min(size, std::max(away, 0.0f) * at_one_meter / extent.scale);
            }
        }
        // They are often everywhere.
        for (const RenderScene::CopiedMesh& entry : scene.copies) {
            if (entry.mesh >= builtin) needs.pixel_sizes[entry.mesh - builtin] = 0.0f;
        }
    }
    return meshes.update(needs, [this](const auto& work) { send_apart(work); });
}

void Renderer::Impl::make_passes() {
    nvrhi::BufferDesc constants;
    constants.debugName = "frame";
    constants.byteSize = sizeof(FrameConstants);
    constants.isConstantBuffer = true;
    constants.isVolatile = true;
    constants.maxVersions = 16;
    frame_buffer = create_buffer(rhi, constants);

    probes = std::make_unique<ProbeField>(rhi, textures->layout());
    mirror = std::make_unique<LiveMirror>(rhi, textures->layout());
    shafts = std::make_unique<LightShafts>(rhi, width, height);
    shadow_tiles = std::make_unique<ShadowTiles>(rhi, width, height);

    draws.desc.debugName = "draws";
    draws.desc.isDrawIndirectArgs = true;
    draws.desc.initialState = nvrhi::ResourceStates::IndirectArgument;
    draws.desc.keepInitialState = true;
    draws.desc.structStride = sizeof(nvrhi::DrawIndexedIndirectArguments);
    draws.desc.canHaveUAVs = true;
    visible.desc.canHaveUAVs = true;
    hidden_culling = std::make_unique<HiddenCulling>(rhi, depth);

    using Item = nvrhi::BindingLayoutItem;
    const std::vector<Item> inputs[kPassCount] = {
        {},
        {},
        {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0),
         Item::StructuredBuffer_SRV(1), Item::StructuredBuffer_SRV(2),
         Item::StructuredBuffer_SRV(3), Item::StructuredBuffer_SRV(4),
         Item::StructuredBuffer_SRV(6), Item::StructuredBuffer_SRV(7),
         Item::StructuredBuffer_SRV(40), Item::StructuredBuffer_SRV(41), Item::Sampler(0)},
        {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(uint32_t)),
         Item::StructuredBuffer_SRV(0), Item::StructuredBuffer_SRV(1),
         Item::StructuredBuffer_SRV(2), Item::StructuredBuffer_SRV(5),
         Item::StructuredBuffer_SRV(6), Item::StructuredBuffer_SRV(7),
         Item::StructuredBuffer_SRV(40), Item::StructuredBuffer_SRV(41), Item::Sampler(0)},
        {},
        {},
        {},
        {Item::VolatileConstantBuffer(0), Item::Texture_SRV(0), Item::Texture_SRV(1),
         Item::Texture_SRV(2)},
        {Item::VolatileConstantBuffer(0), Item::Texture_SRV(0), Item::Texture_SRV(1),
         Item::Texture_SRV(2), Item::Texture_SRV(3), Item::Texture_SRV(4)},
        {},
        {},
        {},
        {Item::VolatileConstantBuffer(0),
         Item::Texture_SRV(0),
         Item::Texture_SRV(1),
         Item::Texture_SRV(2),
         Item::StructuredBuffer_SRV(3),
         Item::Texture_SRV(4),
         Item::StructuredBuffer_SRV(5),
         Item::Texture_SRV(6),
         Item::Texture_SRV(7),
         Item::Texture_SRV(8),
         Item::Texture_SRV(9),
         Item::Texture_SRV(10),
         Item::Texture_SRV(11),
         Item::Texture_SRV(12),
         Item::Texture_SRV(13),
         Item::Texture_SRV(22),
         Item::Texture_SRV(14),
         Item::StructuredBuffer_SRV(15),
         Item::StructuredBuffer_SRV(16),
         Item::Texture_SRV(17),
         Item::Texture_SRV(18),
         Item::Texture_SRV(19),
         Item::Texture_SRV(20),
         Item::Texture_SRV(21),
         Item::Texture_SRV(24),
         Item::Texture_SRV(25),
         Item::Texture_SRV(26),
         Item::Texture_SRV(29),
         Item::Sampler(1),
         Item::Sampler(2)},
        {Item::VolatileConstantBuffer(0), Item::Texture_SRV(0), Item::Texture_SRV(1),
         Item::Texture_SRV(2)},
        {},
        {},
        {Item::VolatileConstantBuffer(0),
         Item::StructuredBuffer_SRV(0),
         Item::StructuredBuffer_SRV(1),
         Item::StructuredBuffer_SRV(2),
         Item::StructuredBuffer_SRV(3),
         Item::Texture_SRV(4),
         Item::StructuredBuffer_SRV(5),
         Item::StructuredBuffer_SRV(6),
         Item::StructuredBuffer_SRV(7),
         Item::StructuredBuffer_SRV(40),
         Item::StructuredBuffer_SRV(41),
         Item::Texture_SRV(8),
         Item::Texture_SRV(9),
         Item::Texture_SRV(10),
         Item::Texture_SRV(11),
         Item::Texture_SRV(12),
         Item::Texture_SRV(13),
         Item::Texture_SRV(22),
         Item::StructuredBuffer_SRV(15),
         Item::StructuredBuffer_SRV(16),
         Item::Texture_SRV(17),
         Item::Texture_SRV(20),
         Item::Texture_SRV(21),
         Item::Texture_SRV(29),
         Item::Texture_SRV(30),
         Item::Texture_SRV(31),
         Item::Sampler(0),
         Item::Sampler(1),
         Item::Sampler(2),
         Item::StructuredBuffer_UAV(0),
         Item::StructuredBuffer_UAV(1)},
        {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0),
         Item::StructuredBuffer_SRV(1), Item::Texture_SRV(2)},
        {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0), Item::Texture_SRV(1),
         Item::StructuredBuffer_SRV(2), Item::StructuredBuffer_SRV(3), Item::Texture_SRV(4),
         Item::StructuredBuffer_SRV(5), Item::Texture_SRV(8), Item::Texture_SRV(9),
         Item::Texture_SRV(10), Item::Texture_SRV(11), Item::Texture_SRV(12), Item::Texture_SRV(13),
         Item::Texture_SRV(22), Item::Texture_SRV(29), Item::Sampler(0), Item::Sampler(1),
         Item::Sampler(2)},
        {},
        {},
        {},
        {},
        {Item::VolatileConstantBuffer(0), Item::Texture_SRV(0), Item::Texture_SRV(1),
         Item::Texture_SRV(2), Item::Texture_SRV(3), Item::Sampler(0)},
        {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0), Item::Texture_SRV(1),
         Item::StructuredBuffer_SRV(2), Item::Sampler(0)},
    };
    const nvrhi::FramebufferDesc outputs[kPassCount] = {
        {},
        {},
        nvrhi::FramebufferDesc()
            .addColorAttachment(albedo)
            .addColorAttachment(normal)
            .addColorAttachment(hdr)
            .addColorAttachment(surface_normal)
            .addColorAttachment(velocity)
            .setDepthAttachment(depth),
        shadow_framebuffers[0]->getDesc(),
        {},
        {},
        {},
        nvrhi::FramebufferDesc().addColorAttachment(raw_occlusion),
        nvrhi::FramebufferDesc().addColorAttachment(occlusion).addColorAttachment(
            occlusion_history),
        {},
        {},
        {},
        nvrhi::FramebufferDesc().addColorAttachment(hdr),
        nvrhi::FramebufferDesc().addColorAttachment(hdr),
        {},
        {},
        nvrhi::FramebufferDesc().setDepthAttachment(
            nvrhi::FramebufferAttachment().setTexture(depth).setReadOnly(true)),
        nvrhi::FramebufferDesc().addColorAttachment(hdr),
        nvrhi::FramebufferDesc().addColorAttachment(hdr),
        {},
        {},
        {},
        {},
        nvrhi::FramebufferDesc().addColorAttachment(final),
        nvrhi::FramebufferDesc().addColorAttachment(final),
        {},
    };
    const ShaderCode none{};
    const ShaderCode fullscreen = shaders::fullscreen_vert();
    // clang-format off
    const ShaderCode code[kPassCount][2] = {
        {none, none},
        {none, none},
        {shaders::gbuffer_vert(), shaders::gbuffer_frag()},
        {shaders::shadow_vert(), none},
        {none, none},
        {none, none},
        {none, none},
        {fullscreen, shaders::occlusion_frag()},
        {fullscreen, shaders::occlusion_blur_frag()},
        {none, none},
        {none, none},
        {none, none},
        {fullscreen, shaders::lighting_frag()},
        {fullscreen, shaders::skin_frag()},
        {none, none},
        {none, none},
        {shaders::gbuffer_vert(), shaders::transparent_frag()},
        {fullscreen, shaders::transparent_resolve_frag()},
        {shaders::particle_vert(), shaders::particle_frag()},
        {none, none},
        {none, none},
        {none, none},
        {none, none},
        {fullscreen, shaders::tonemap_frag()},
        {shaders::ui_vert(), shaders::ui_frag()},
        {none, none},
    };
    // clang-format on

    for (int i = 0; i < kPassCount; ++i) {
        Pass& pass = passes[i];
        for (nvrhi::TimerQueryHandle& timer : pass.timers) timer = rhi->createTimerQuery();
        if (!is_drawn_here(i)) continue;
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::AllGraphics;
        layout.bindings = inputs[i];
        pass.layout = rhi->createBindingLayout(layout);
        pass.framebuffer = rhi->createFramebuffer(outputs[i]);

        nvrhi::GraphicsPipelineDesc desc;
        desc.VS = make_shader(code[i][0], nvrhi::ShaderType::Vertex);
        if (code[i][1].size > 0) desc.PS = make_shader(code[i][1], nvrhi::ShaderType::Pixel);
        desc.bindingLayouts = {pass.layout};
        const bool has_images = i == kGbuffer || i == kShadows || i == kTransparent;
        if (has_images || i == kParticles || i == kUi)
            desc.bindingLayouts.push_back(textures->layout());
        nvrhi::RenderState& state = desc.renderState;
        state.rasterState.cullMode = nvrhi::RasterCullMode::None;
        state.depthStencilState.depthTestEnable = false;
        state.depthStencilState.depthWriteEnable = false;
        if (has_images) {
            // Depth runs from 1 at the near plane to 0 at the far plane, which keeps float
            // precision even over distance.
            state.depthStencilState.depthTestEnable = true;
            state.depthStencilState.depthWriteEnable = i != kTransparent;
            state.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Greater;
        }
        // Shadow maps keep both sides of a mesh, so that thin, one-sided meshes block light too.
        state.rasterState.frontCounterClockwise = true;
        if (i == kUi || i == kParticles) {
            // Colors arrive multiplied by their opacity.
            state.blendState.targets[0].blendEnable = true;
            state.blendState.targets[0].srcBlend = nvrhi::BlendFactor::One;
            state.blendState.targets[0].destBlend = nvrhi::BlendFactor::InvSrcAlpha;
            // Keeps the image opaque where the UI is see-through.
            state.blendState.targets[0].destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
        }
        if (i == kLighting) {
            // The G-buffer pass already wrote emitted light into this target. Alpha is what fog
            // leaves of it.
            state.blendState.targets[0].blendEnable = true;
            state.blendState.targets[0].srcBlend = nvrhi::BlendFactor::One;
            state.blendState.targets[0].destBlend = nvrhi::BlendFactor::SrcAlpha;
        }
        if (i == kSkin) {
            state.blendState.targets[0].blendEnable = true;
            state.blendState.targets[0].srcBlend = nvrhi::BlendFactor::One;
            state.blendState.targets[0].destBlend = nvrhi::BlendFactor::One;
        }
        if (i == kTransparentResolve) {
            state.blendState.targets[0].blendEnable = true;
            state.blendState.targets[0].srcBlend = nvrhi::BlendFactor::One;
            state.blendState.targets[0].destBlend = nvrhi::BlendFactor::SrcAlpha;
        }
        const nvrhi::FramebufferInfo& info = pass.framebuffer->getFramebufferInfo();
        pipeline_descs[i] = desc;
        pass.pipeline = rhi->createGraphicsPipeline(desc, info);
        const auto make_kinds = [&](Layer layer) {
            for (const Facing facing : {kFront, kMirrored, kBothSides}) {
                set_facing(state.rasterState, facing);
                pipelines[DrawKind{layer, facing}.index()] =
                    rhi->createGraphicsPipeline(desc, info);
            }
        };
        if (i == kGbuffer) {
            make_kinds(kSolid);
            desc.PS = make_shader(shaders::gbuffer_cutout_frag(), nvrhi::ShaderType::Pixel);
            make_kinds(kCutout);
        } else if (i == kTransparent) {
            make_kinds(kSeeThrough);
        } else if (i == kShadows) {
            desc.VS = make_shader(shaders::shadow_cutout_vert(), nvrhi::ShaderType::Vertex);
            desc.PS = make_shader(shaders::shadow_cutout_frag(), nvrhi::ShaderType::Pixel);
            shadow_cutout_pipeline = rhi->createGraphicsPipeline(desc, info);
            nvrhi::GraphicsPipelineDesc clear;
            clear.VS = make_shader(shaders::fullscreen_vert(), nvrhi::ShaderType::Vertex);
            clear.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
            clear.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Always;
            shadow_clear_pipeline = rhi->createGraphicsPipeline(clear, info);
        } else if (i == kLighting) {
            desc.PS = make_shader(shaders::lighting_area_frag(), nvrhi::ShaderType::Pixel);
            area_lighting_pipeline = rhi->createGraphicsPipeline(desc, info);
        }
    }
}

nvrhi::GraphicsPipelineHandle Renderer::Impl::make_custom(nvrhi::GraphicsPipelineDesc desc,
                                                          PassIndex pass,
                                                          const std::vector<uint32_t>* vertex,
                                                          const std::vector<uint32_t>* pixel) {
    const auto shader = [&](const std::vector<uint32_t>& code, nvrhi::ShaderType type) {
        return make_shader({"game shader", code.data(), code.size() * sizeof(uint32_t)}, type);
    };
    if ((vertex != nullptr && vertex->empty()) || (pixel != nullptr && pixel->empty())) {
        return nullptr;
    }
    if (vertex != nullptr) desc.VS = shader(*vertex, nvrhi::ShaderType::Vertex);
    if (pixel != nullptr) desc.PS = shader(*pixel, nvrhi::ShaderType::Pixel);
    nvrhi::IFramebuffer* const target =
        pass == kGbuffer && is_rich ? rich->gbuffer.Get() : passes[pass].framebuffer.Get();
    return rhi->createGraphicsPipeline(desc, target->getFramebufferInfo());
}

void Renderer::Impl::make_rich() {
    Rich made;
    made.finish = make_target("finish", nvrhi::Format::RGBA8_UNORM);
    made.skin_light = make_target("skin light", nvrhi::Format::RGBA16_FLOAT);
    nvrhi::FramebufferDesc gbuffer = passes[kGbuffer].framebuffer->getDesc();
    made.gbuffer = rhi->createFramebuffer(gbuffer.addColorAttachment(made.finish));
    nvrhi::FramebufferDesc lighting = passes[kLighting].framebuffer->getDesc();
    made.lighting = rhi->createFramebuffer(lighting.addColorAttachment(made.skin_light));
    for (const Layer layer : {kSolid, kCutout}) {
        nvrhi::GraphicsPipelineDesc desc = pipeline_descs[kGbuffer];
        desc.PS = make_shader(
            layer == kSolid ? shaders::gbuffer_rich_frag() : shaders::gbuffer_rich_cutout_frag(),
            nvrhi::ShaderType::Pixel);
        for (const Facing facing : {kFront, kMirrored, kBothSides}) {
            set_facing(desc.renderState.rasterState, facing);
            made.pipelines[DrawKind{layer, facing}.index()] =
                rhi->createGraphicsPipeline(desc, made.gbuffer->getFramebufferInfo());
        }
    }
    nvrhi::GraphicsPipelineDesc desc = pipeline_descs[kLighting];
    desc.PS = make_shader(shaders::lighting_rich_frag(), nvrhi::ShaderType::Pixel);
    made.lighting_pipeline = rhi->createGraphicsPipeline(desc, made.lighting->getFramebufferInfo());
    rich = std::move(made);
}

void Renderer::Impl::make_glass() {
    Glass made;
    // Half floats, because a number of a material does not fit into less.
    made.back = make_target("glass back", nvrhi::Format::RGBA16_FLOAT);
    made.back_depth = make_target("glass back depth", nvrhi::Format::D32);
    made.framebuffer = rhi->createFramebuffer(
        nvrhi::FramebufferDesc().addColorAttachment(made.back).setDepthAttachment(made.back_depth));
    glass = std::move(made);
}

nvrhi::IGraphicsPipeline* Renderer::Impl::glass_pipeline(Facing facing, uint32_t index) {
    const std::shared_ptr<const CustomShader>& shader = shown_shaders[index];
    const bool moves = shader && shader->has_vertex();
    nvrhi::GraphicsPipelineHandle& made =
        moves ? custom_pipelines[shader].glass_backs[facing] : glass->pipelines[facing];
    if (made) return made;
    // Draws like the G-buffer, but the sides that it leaves out.
    nvrhi::GraphicsPipelineDesc desc = pipeline_descs[kGbuffer];
    set_facing(desc.renderState.rasterState, facing);
    desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::Front;
    desc.PS = make_shader(shaders::glass_back_frag(), nvrhi::ShaderType::Pixel);
    if (moves) {
        const std::vector<uint32_t>& code = shader->code(CustomShader::Stage::kVertex);
        desc.VS = make_shader({"game shader", code.data(), code.size() * sizeof(uint32_t)},
                              nvrhi::ShaderType::Vertex);
    }
    made = rhi->createGraphicsPipeline(desc, glass->framebuffer->getFramebufferInfo());
    return made;
}

void Renderer::Impl::draw_wires() {
    const auto make = [&](nvrhi::GraphicsPipelineDesc desc) {
        set_facing(desc.renderState.rasterState, kBothSides);
        return rhi->createGraphicsPipeline(desc,
                                           passes[kGbuffer].framebuffer->getFramebufferInfo());
    };
    const auto make_both = [&](nvrhi::IShader* vertices, nvrhi::GraphicsPipelineHandle& shapes,
                               nvrhi::GraphicsPipelineHandle& lines) {
        // Black shapes hide the lines behind them.
        nvrhi::GraphicsPipelineDesc desc = pipeline_descs[kGbuffer];
        desc.VS = vertices;
        desc.PS = nullptr;
        for (nvrhi::BlendState::RenderTarget& target : desc.renderState.blendState.targets) {
            target.colorWriteMask = nvrhi::ColorMask(0);
        }
        shapes = make(desc);
        desc = pipeline_descs[kGbuffer];
        desc.VS = vertices;
        desc.renderState.rasterState.fillMode = nvrhi::RasterFillMode::Wireframe;
        desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::GreaterOrEqual;
        // Toward the camera, or the shape that a line belongs to would hide half of it.
        desc.renderState.rasterState.depthBias = 4;
        desc.renderState.rasterState.slopeScaledDepthBias = 1.0f;
        lines = make(desc);
    };
    if (!wires) make_both(pipeline_descs[kGbuffer].VS, wire_shapes, wires);
    for (const auto& shader : shown_shaders) {
        if (!shader || !shader->is_grass() || custom_pipelines[shader].wires) continue;
        CustomPipelines& all = custom_pipelines[shader];
        const std::vector<uint32_t>& code = shader->code(CustomShader::Stage::kVertex);
        make_both(make_shader({"grass", code.data(), code.size() * sizeof(uint32_t)},
                              nvrhi::ShaderType::Vertex),
                  all.wire_shapes, all.wires);
    }
    nvrhi::GraphicsState state = pass_state(kGbuffer);
    for (const bool lines : {false, true}) {
        for (const DrawBatch& batch : camera_draws) {
            const auto& shader = shown_shaders[batch.shader];
            nvrhi::IGraphicsPipeline* pipeline = lines ? wires : wire_shapes;
            if (shader && shader->is_grass()) {
                const CustomPipelines& all = custom_pipelines[shader];
                pipeline = lines ? all.wires : all.wire_shapes;
            }
            if (state.pipeline != pipeline) {
                state.pipeline = pipeline;
                commands->setGraphicsState(state);
            }
            draw_range(batch.range);
        }
    }
}

nvrhi::IGraphicsPipeline* Renderer::Impl::pipeline(size_t kind, uint32_t index) {
    const std::shared_ptr<const CustomShader>& shader = shown_shaders[index];
    const Layer layer = static_cast<Layer>(kind / kFacingCount);
    const bool with_finish = is_rich && layer != kSeeThrough;
    nvrhi::IGraphicsPipeline* const own =
        with_finish ? rich->pipelines[kind].Get() : pipelines[kind].Get();
    if (!shader) return own;
    CustomPipelines& all = custom_pipelines[shader];
    nvrhi::GraphicsPipelineHandle& made = with_finish ? all.rich_meshes[kind] : all.meshes[kind];
    if (made) return made;
    const Facing facing = static_cast<Facing>(kind % kFacingCount);
    const PassIndex pass = layer == kSeeThrough ? kTransparent : kGbuffer;
    nvrhi::GraphicsPipelineDesc desc = pipeline_descs[pass];
    set_facing(desc.renderState.rasterState, facing);
    using Stage = CustomShader::Stage;
    constexpr Stage kPixelStages[] = {Stage::kSolid, Stage::kCutout, Stage::kSeeThrough};
    constexpr Stage kRichStages[] = {Stage::kRichSolid, Stage::kRichCutout};
    const Stage pixel_stage = with_finish ? kRichStages[layer] : kPixelStages[layer];
    // Both stages are always the game's, because they pass on more than Kiln's own.
    made = make_custom(desc, pass, &shader->code(Stage::kVertex), &shader->code(pixel_stage));
    return made ? made.Get() : own;
}

nvrhi::IGraphicsPipeline* Renderer::Impl::shadow_pipeline(bool solid, uint32_t index) {
    const std::shared_ptr<const CustomShader>& shader = shown_shaders[index];
    nvrhi::IGraphicsPipeline* const own =
        solid ? passes[kShadows].pipeline.Get() : shadow_cutout_pipeline.Get();
    if (!shader || (solid && !shader->has_vertex())) return own;
    nvrhi::GraphicsPipelineHandle& made = custom_pipelines[shader].shadows[solid ? 0 : 1];
    if (made) return made;
    using Stage = CustomShader::Stage;
    made = solid ? make_custom(pipeline_descs[kShadows], kShadows,
                               &shader->code(Stage::kShadowVertex), nullptr)
                 : make_custom(pipeline_descs[kShadows], kShadows,
                               &shader->code(Stage::kShadowCutoutVertex),
                               &shader->code(Stage::kShadowCutout));
    return made ? made.Get() : own;
}

nvrhi::IGraphicsPipeline* Renderer::Impl::picture_pipeline() {
    if (!picture_shader || !picture_shader->has_picture()) return passes[kTonemap].pipeline;
    nvrhi::GraphicsPipelineHandle& made = custom_pipelines[picture_shader].picture;
    if (!made) {
        made = make_custom(pipeline_descs[kTonemap], kTonemap, nullptr,
                           &picture_shader->code(CustomShader::Stage::kPicture));
    }
    return made ? made.Get() : passes[kTonemap].pipeline.Get();
}

void Renderer::Impl::bind() {
    nvrhi::ITexture* const picture = temporal ? temporal->result() : hdr.Get();
    nvrhi::ITexture* const behind = picture_copy ? picture_copy->result() : no_reflections.Get();
    lens.bind({frame_buffer, depth, velocity, picture}, lens_focus, lens_motion);
    using Item = nvrhi::BindingSetItem;
    const std::vector<Item> resources[kPassCount] = {
        {},
        {},
        {Item::ConstantBuffer(0, frame_buffer), Item::StructuredBuffer_SRV(0, meshes.vertices()),
         Item::StructuredBuffer_SRV(1, instances.handle),
         Item::StructuredBuffer_SRV(2, materials.handle),
         Item::StructuredBuffer_SRV(3, decals.handle),
         Item::StructuredBuffer_SRV(4, decal_sets.handle),
         Item::StructuredBuffer_SRV(6, visible.handle), Item::StructuredBuffer_SRV(7, heights),
         Item::StructuredBuffer_SRV(40, copies.copies()),
         Item::StructuredBuffer_SRV(41, copies.fields()), Item::Sampler(0, material_sampler)},
        {Item::ConstantBuffer(0, frame_buffer), Item::PushConstants(1, sizeof(uint32_t)),
         Item::StructuredBuffer_SRV(0, meshes.vertices()),
         Item::StructuredBuffer_SRV(1, instances.handle),
         Item::StructuredBuffer_SRV(2, materials.handle),
         Item::StructuredBuffer_SRV(5, shadow_views.handle),
         Item::StructuredBuffer_SRV(6, visible.handle), Item::StructuredBuffer_SRV(7, heights),
         Item::StructuredBuffer_SRV(40, copies.copies()),
         Item::StructuredBuffer_SRV(41, copies.fields()), Item::Sampler(0, material_sampler)},
        {},
        {},
        {},
        {Item::ConstantBuffer(0, frame_buffer), Item::Texture_SRV(0, surface_normal),
         Item::Texture_SRV(1, depth), Item::Texture_SRV(2, small_depth->result())},
        {Item::ConstantBuffer(0, frame_buffer), Item::Texture_SRV(0, surface_normal),
         Item::Texture_SRV(1, depth), Item::Texture_SRV(2, raw_occlusion),
         Item::Texture_SRV(3, velocity), Item::Texture_SRV(4, old_occlusion_history)},
        {},
        {},
        {},
        {Item::ConstantBuffer(0, frame_buffer),
         Item::Texture_SRV(0, albedo),
         Item::Texture_SRV(1, normal),
         Item::Texture_SRV(2, depth),
         Item::StructuredBuffer_SRV(3, lights.handle),
         Item::Texture_SRV(4, shadow_maps),
         Item::StructuredBuffer_SRV(5, shadow_views.handle),
         Item::Texture_SRV(6, occlusion),
         Item::Texture_SRV(7, surface_normal),
         Item::Texture_SRV(8, sky_maps.background()),
         Item::Texture_SRV(9, sky_maps.reflection()),
         Item::Texture_SRV(10, sky_maps.diffuse()),
         Item::Texture_SRV(11, probes->irradiance()),
         Item::Texture_SRV(12, probes->distance()),
         Item::Texture_SRV(13, probes->reflection()),
         Item::Texture_SRV(22, probes->places()),
         Item::Texture_SRV(14, reflections ? reflections->result() : no_reflections.Get()),
         Item::StructuredBuffer_SRV(15, light_sets.handle),
         Item::StructuredBuffer_SRV(16, area_light_table.handle),
         Item::Texture_SRV(17, mirror->result()),
         Item::Texture_SRV(18, shafts->result()),
         Item::Texture_SRV(19, rich ? rich->finish.Get() : no_reflections.Get()),
         Item::Texture_SRV(20, shadow_tiles->tiles()),
         Item::Texture_SRV(21, shadow_tiles->edges()),
         Item::Texture_SRV(24, sky_painter.view()),
         Item::Texture_SRV(25, sky_painter.clouds()),
         Item::Texture_SRV(26, sky_painter.through()),
         Item::Texture_SRV(29, sky_painter.shade()),
         Item::Sampler(1, shadow_sampler),
         Item::Sampler(2, sky_maps.sampler())},
        {Item::ConstantBuffer(0, frame_buffer),
         Item::Texture_SRV(0, rich ? rich->skin_light.Get() : no_reflections.Get()),
         Item::Texture_SRV(1, depth), Item::Texture_SRV(2, albedo)},
        {},
        {},
        {Item::ConstantBuffer(0, frame_buffer),
         Item::StructuredBuffer_SRV(0, meshes.vertices()),
         Item::StructuredBuffer_SRV(1, instances.handle),
         Item::StructuredBuffer_SRV(2, materials.handle),
         Item::StructuredBuffer_SRV(3, lights.handle),
         Item::Texture_SRV(4, shadow_maps),
         Item::StructuredBuffer_SRV(5, shadow_views.handle),
         Item::StructuredBuffer_SRV(6, visible.handle),
         Item::StructuredBuffer_SRV(7, heights),
         Item::StructuredBuffer_SRV(40, copies.copies()),
         Item::StructuredBuffer_SRV(41, copies.fields()),
         Item::Texture_SRV(8, sky_maps.background()),
         Item::Texture_SRV(9, sky_maps.reflection()),
         Item::Texture_SRV(10, sky_maps.diffuse()),
         Item::Texture_SRV(11, probes->irradiance()),
         Item::Texture_SRV(12, probes->distance()),
         Item::Texture_SRV(13, probes->reflection()),
         Item::Texture_SRV(22, probes->places()),
         Item::StructuredBuffer_SRV(15, light_sets.handle),
         Item::StructuredBuffer_SRV(16, area_light_table.handle),
         Item::Texture_SRV(17, mirror->result()),
         Item::Texture_SRV(20, behind),
         Item::Texture_SRV(21, depth),
         Item::Texture_SRV(29, sky_painter.shade()),
         Item::Texture_SRV(30, glass ? glass->back.Get() : no_reflections.Get()),
         Item::Texture_SRV(31, glass ? glass->back_depth.Get() : no_reflections.Get()),
         Item::Sampler(0, material_sampler),
         Item::Sampler(1, shadow_sampler),
         Item::Sampler(2, sky_maps.sampler()),
         Item::StructuredBuffer_UAV(0, fragment_heads),
         Item::StructuredBuffer_UAV(1, fragments)},
        {Item::ConstantBuffer(0, frame_buffer), Item::StructuredBuffer_SRV(0, fragment_heads),
         Item::StructuredBuffer_SRV(1, fragments), Item::Texture_SRV(2, behind)},
        {Item::ConstantBuffer(0, frame_buffer), Item::StructuredBuffer_SRV(0, sprites.handle),
         Item::Texture_SRV(1, depth), Item::StructuredBuffer_SRV(2, materials.handle),
         Item::StructuredBuffer_SRV(3, lights.handle), Item::Texture_SRV(4, shadow_maps),
         Item::StructuredBuffer_SRV(5, shadow_views.handle),
         Item::Texture_SRV(8, sky_maps.background()), Item::Texture_SRV(9, sky_maps.reflection()),
         Item::Texture_SRV(10, sky_maps.diffuse()), Item::Texture_SRV(11, probes->irradiance()),
         Item::Texture_SRV(12, probes->distance()), Item::Texture_SRV(13, probes->reflection()),
         Item::Texture_SRV(22, probes->places()), Item::Texture_SRV(29, sky_painter.shade()),
         Item::Sampler(0, picture_sampler), Item::Sampler(1, shadow_sampler),
         Item::Sampler(2, sky_maps.sampler())},
        {},
        {},
        {},
        {},
        {Item::ConstantBuffer(0, frame_buffer), Item::Texture_SRV(0, lens.result()),
         Item::Texture_SRV(1, bloom.result()), Item::Texture_SRV(2, depth),
         Item::Texture_SRV(3, left ? left->final_image() : no_reflections.Get()),
         Item::Sampler(0, bloom.sampler())},
        {Item::ConstantBuffer(0, frame_buffer), Item::StructuredBuffer_SRV(0, quads.handle),
         Item::Texture_SRV(1, glyphs), Item::StructuredBuffer_SRV(2, materials.handle),
         Item::Sampler(0, picture_sampler)},
    };
    for (int i = 0; i < kPassCount; ++i) {
        if (!is_drawn_here(i)) continue;
        nvrhi::BindingSetDesc desc;
        for (const Item& item : resources[i]) desc.addItem(item);
        passes[i].bindings = rhi->createBindingSet(desc, passes[i].layout);
    }
    bloom.bind(lens.result());
    meter.bind(temporal ? temporal->result() : hdr.Get());
    sky_painter.bind(frame_buffer, depth);
    if (swarms) swarms->bind(frame_buffer);
    if (temporal) temporal->bind(frame_buffer, hdr, depth, velocity, sky_painter.cloud_distance());
    small_depth->bind(frame_buffer, depth);
    if (reflections) {
        reflections->bind({frame_buffer, normal, depth, small_depth->result(), velocity, picture});
    }
    const ProbeField::Resources around{
        frame_buffer,          meshes.vertices(),     heights,
        meshes.indices(),      instances.handle,      copies.copies(),
        copies.fields(),       materials.handle,      visible.handle,
        lights.handle,         shadow_views.handle,   shadow_maps,
        sky_maps.background(), sky_maps.reflection(), sky_maps.diffuse(),
        sky_painter.shade(),   material_sampler,      shadow_sampler,
        sky_maps.sampler()};
    probes->bind(around);
    mirror->bind(*probes, around);
    if (water) {
        water->bind(*probes, around,
                    {light_sets.handle, area_light_table.handle, mirror->result(), behind, albedo,
                     occlusion, normal, sky_painter.clouds()});
    }
    if (fluid_surface) {
        fluid_surface->bind(*probes, around,
                            {light_sets.handle, area_light_table.handle, mirror->result(), behind});
    }
    shafts->bind({frame_buffer, depth, lights.handle, shadow_maps, shadow_views.handle,
                  shadow_sampler, sky_painter.shade(), sky_maps.sampler()});
    shadow_tiles->bind({frame_buffer, depth, normal, surface_normal, lights.handle,
                        light_sets.handle, shadow_maps, shadow_views.handle, sky_painter.shade(),
                        shadow_sampler, sky_maps.sampler(),
                        rich ? rich->finish.Get() : no_reflections.Get()});
}

FrameConstants Renderer::Impl::frame_constants(const RenderScene& scene) {
    camera = scene.camera;
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    // Near and far are swapped on purpose: see the depth test in make_passes.
    const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(camera.fov), aspect,
                                                       camera.far_plane, camera.near_plane);
    const glm::mat4 view_projection = projection * glm::inverse(scene.camera_world);
    const uint64_t age = frame_number - first_frame;
    FrameConstants frame{};
    frame.view_projection = view_projection;
    if (options.antialiasing) {
        const uint32_t index = static_cast<uint32_t>(age % kJitterCount) + 1;
        const glm::vec2 jitter(spread(index, 2) - 0.5f, spread(index, 3) - 0.5f);
        // Pixel rows count downward.
        const glm::vec3 offset(2.0f * jitter.x / static_cast<float>(width),
                               -2.0f * jitter.y / static_cast<float>(height), 0.0f);
        frame.view_projection = glm::translate(glm::mat4(1.0f), offset) * view_projection;
        // Kept small, because the shader turns it into a float.
        frame.jitter = glm::vec4(jitter, static_cast<float>(age % 1024), age > 0 ? 1.0f : 0.0f);
    }
    if (age == 0) hidden_culling->forget();
    culling_view.to_view = glm::inverse(scene.camera_world);
    const glm::vec2 moved = 2.0f * glm::vec2(frame.jitter) / glm::vec2(width, height);
    culling_view.projection = {projection[0][0], projection[1][1], moved.x, -moved.y};
    culling_view.depth = {1.0f / camera.near_plane - 1.0f / camera.far_plane,
                          1.0f / camera.far_plane, camera.near_plane, 0.0f};
    culling_view.size = {width, height, 0.0f, 0.0f};
    frame.previous_view_projection = age > 0 ? previous_view_projection : view_projection;
    previous_view_projection = view_projection;
    frame.depth_to_distance = {1.0f / camera.near_plane - 1.0f / camera.far_plane,
                               1.0f / camera.far_plane, 0.0f, 0.0f};
    bloom_strength = camera.bloom;
    frame.output_size_bloom = {static_cast<float>(output_width), static_cast<float>(output_height),
                               bloom_strength, options.antialiasing ? camera.sharpness : 0.0f};
    frame.fog_color_density = glm::vec4(scene.fog.color, scene.fog.density);
    has_shafts = scene.fog.shafts > 0.0f && scene.fog.density > 0.0f;
    const float time = static_cast<float>(scene.time);
    frame.fog_shape = {scene.fog.height, scene.fog.falloff, time,
                       has_shafts ? scene.fog.shafts : 0.0f};
    constexpr float kLargestBlur = 0.035f;
    frame.lens = {far_blur(camera), camera.focus, kLargestBlur,
                  camera.shutter / std::max(scene.frame_seconds, 1e-3f)};
    Film film;
    film.look = FilmLook::kNeutral;
    if (scene.film) film = *scene.film;
    frame.film = {film.look == FilmLook::kFilm ? 1.0f : 0.0f, film.contrast, film.saturation,
                  film.vignette};
    frame.film_noise = {film.grain, film.fringe, film.streaks, static_cast<float>(age % 251)};
    const bool tinted = film.shadows != glm::vec3(1.0f) || film.highlights != glm::vec3(1.0f);
    frame.film_shadows = glm::vec4(film.shadows, tinted ? 1.0f : 0.0f);
    frame.film_highlights = glm::vec4(film.highlights, 0.0f);
    frame.clock = {time, age > 0 ? last_time : time, static_cast<float>(decal_count),
                   static_cast<float>(probes->grids().size())};
    last_time = time;
    frame.picture_parameters = scene.picture_values;
    const glm::vec4 clouds_before = air.cloud_move;
    const bool had_clouds = age > 0 && air.clouds.x > 0.0f;
    air = SkyPainter::constants(scene);
    if (had_clouds && air.clouds.x > 0.0f) {
        air.cloud_step.x = air.cloud_move.x - clouds_before.x;
        air.cloud_step.y = air.cloud_move.y - clouds_before.y;
    }
    frame.sky_painter = air;
    picture_shader = scene.picture_shader;
    if (shown_mirror >= 0) {
        const RenderScene::MirrorPlace& place = scene.mirrors[static_cast<size_t>(shown_mirror)];
        frame.mirror = glm::vec4(place.position, place.radius);
    }
    frame.seen = glm::vec4(seen_part, -1.0f, 0.0f);
    if (shows_left) {
        const Compare& compare = scene.comparison->settings;
        frame.seen.z = compare.split;
        frame.seen.w = std::tan(glm::radians(compare.angle));
        frame.compare_line = glm::vec4(compare.line_color, 0.5f * compare.line);
    }
    frame.camera_position = scene.camera_world[3];
    if (water) {
        if (const std::optional<WaterPass::Around> around = water->around_camera()) {
            frame.water_color = around->color_clarity;
            frame.water_light = around->light_height;
        }
    }
    if (!scene.draws_all) {
        frame.levels.x = options.level_error * 2.0f *
                         std::tan(glm::radians(scene.camera.fov) * 0.5f) /
                         static_cast<float>(height);
    }
    frame.environment = glm::vec4(scene.environment, 0.0f);
    frame.light_count = static_cast<uint32_t>(scene.lights.size());
    frame.exposure = std::exp2(camera.exposure + auto_exposure.value_or(0.0f));
    frame.target_size = {static_cast<float>(width), static_cast<float>(height)};
    // Without light from the environment there is nothing to occlude.
    const float occlusion_radius =
        scene.environment == glm::vec3(0.0f) ? 0.0f : scene.occlusion_radius;
    frame.camera_right_occlusion_radius =
        glm::vec4(glm::normalize(glm::vec3(scene.camera_world[0])), occlusion_radius);
    frame.camera_up_pixel_scale = glm::vec4(glm::normalize(glm::vec3(scene.camera_world[1])),
                                            0.5f * static_cast<float>(height) * projection[1][1]);
    const float rotation = glm::radians(scene.sky_rotation);
    frame.sky = {std::cos(rotation), std::sin(rotation), sky_maps.reflection_levels(), 0.0f};
    uint32_t first_probe = 0;
    static_assert(ProbeField::kMaxGrids <= 4);
    const ProbeMaps maps = share_probe_maps(probe_volumes);
    for (size_t i = 0; i < probes->grids().size(); ++i) {
        frame.probe_maps[static_cast<int>(i)] = maps.of_volume[probes->volumes()[i]];
        const ProbeField::Grid& grid = probes->grids()[i];
        frame.probe_origin[i] = glm::vec4(grid.origin, grid.spacing);
        frame.probe_counts[i] = glm::uvec4(grid.counts, first_probe);
        first_probe += grid.total();
    }
    return frame;
}

// The particles that a view can see, from far to near.
std::vector<GpuSprite> sort_sprites(const RenderScene& scene, const CullView& view) {
    std::vector<std::pair<float, GpuSprite>> seen;
    for (size_t i = 0; i < scene.sprites.size(); ++i) {
        const SpriteBatch& batch = scene.sprites[i];
        for (const Sprite& sprite : batch.sprites) {
            const float radius = 0.75f * sprite.size + 0.5f * glm::length(sprite.motion);
            if (sprite.opacity <= 0.0f || !can_see(view, {sprite.position, radius})) continue;
            const glm::vec3 offset = sprite.position - view.eye;
            seen.emplace_back(-glm::dot(offset, offset),
                              GpuSprite{glm::vec4(sprite.position, sprite.size),
                                        glm::vec4(sprite.color, sprite.opacity),
                                        glm::vec4(sprite.motion, batch.glow),
                                        glm::uvec4(static_cast<uint32_t>(batch.look),
                                                   scene.sprite_materials[i], sprite.seed, 0)});
        }
    }
    std::stable_sort(seen.begin(), seen.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<GpuSprite> sorted;
    sorted.reserve(seen.size());
    for (const auto& [distance, sprite] : seen) sorted.push_back(sprite);
    return sorted;
}

// Writes the vertices of animated meshes, before anything draws them.
void Renderer::Impl::run_deform(const std::vector<DeformJob>& jobs,
                                const std::vector<glm::mat4>& binds,
                                const std::vector<float>& weights) {
    if (jobs.empty()) return;
    poses.upload(rhi, commands, binds);
    shape_weights.upload(rhi, commands, weights);
    using Item = nvrhi::BindingSetItem;
    const nvrhi::BindingSetHandle bindings = deform.bind(
        {Item::StructuredBuffer_UAV(0, meshes.vertices()),
         Item::StructuredBuffer_SRV(0, meshes.skins()), Item::StructuredBuffer_SRV(1, poses.handle),
         Item::StructuredBuffer_SRV(2, meshes.shapes()),
         Item::StructuredBuffer_SRV(3, shape_weights.handle),
         Item::PushConstants(0, sizeof(DeformJob))});
    // Every job writes to its own place, so none has to wait for another.
    commands->setEnableUavBarriersForBuffer(meshes.vertices(), false);
    for (const DeformJob& job : jobs)
        deform.run_groups(commands, bindings, (job.count + 63) / 64, job);
    commands->setEnableUavBarriersForBuffer(meshes.vertices(), true);
}

void Renderer::Impl::choose_probes(const RenderScene& scene) {
    if (!options.probes) return;
    // In a hurry, the result must not depend on what came before.
    if (hurry) probe_volumes.clear();
    const float picture_height = 2.0f * std::tan(glm::radians(scene.camera.fov) * 0.5f);
    ProbeField::Choice choice = ProbeField::choose(scene.probes, glm::vec3(scene.camera_world[3]),
                                                   picture_height, probe_volumes);
    probe_volumes = std::move(choice.volumes);
    if (choice.left_out > 0 && !std::exchange(said_boxes_wait, true)) {
        std::fprintf(stderr,
                     "note: the scene has %zu boxes of light_probes, and only the %zu nearest to "
                     "the camera are used at a time\n",
                     probe_volumes.size() + choice.left_out, probe_volumes.size());
    }
}

void Renderer::Impl::upload_scene(const RenderScene& scene, bool sky_changed) {
    bool replaced = std::exchange(left_is_new, false) || sky_changed;
    replaced = upload_meshes(scene) || replaced;
    replaced = upload_heights(scene) || replaced;
    const std::vector<MeshRange>& ranges = meshes.ranges();
    const MeshRange& patch = meshes.patch();
    const MeshRange& block = meshes.block();
    const auto kind = [&](uint32_t material, const glm::mat4& world) {
        return draw_kind(scene.materials[material], world);
    };
    // Pipelines of files that have changed since are not needed anymore.
    std::erase_if(custom_pipelines, [](const auto& entry) { return entry.first.use_count() == 1; });
    shown_shaders = {nullptr};
    std::vector<uint32_t> material_shaders;
    for (const TexturedMaterial& material : scene.materials) {
        const auto found = std::find(shown_shaders.begin(), shown_shaders.end(), material.custom);
        material_shaders.push_back(static_cast<uint32_t>(found - shown_shaders.begin()));
        if (found == shown_shaders.end()) shown_shaders.push_back(material.custom);
    }
    is_rich = has_skin = shows_glass = false;
    shows_wires = scene.wireframe && gpu.info().wireframe;
    const auto find_finish = [&](uint32_t index) {
        const TexturedMaterial& material = scene.materials[index];
        if (material.transparency == Transparency::kGlass) return;
        if (material.finish == Finish::kPlain) return;
        // Leaves also have less shine, see surface_finish().
        if (material.finish_strength <= 0.0f && material.finish != Finish::kLeaf) return;
        is_rich = true;
        has_skin = has_skin || material.finish == Finish::kSkin;
    };
    for (const RenderScene::Instance& instance : scene.instances) find_finish(instance.material);
    for (const RenderScene::CopiedMesh& entry : scene.copies) find_finish(entry.material);
    for (const RenderScene::Ground& ground : scene.grounds) find_finish(ground.material);
    if (is_rich && !rich) {
        make_rich();
        replaced = true;
    }
    if (!scene.swarms.empty() && !swarms) {
        swarms = std::make_unique<Swarms>(
            rhi, Swarms::Targets{passes[kGbuffer].framebuffer, hdr, depth});
        replaced = true;
    }
    if (swarms) swarms->update(commands, scene, frame_number != first_frame);
    if (!scene.fluids.empty() && !fluids) {
        fluids = std::make_unique<Fluids>(rhi);
        fluid_surface = std::make_unique<FluidSurface>(rhi, hdr, velocity, depth);
        replaced = true;
    }
    if (!scene.waters.empty() && !water) {
        water = std::make_unique<WaterPass>(rhi, hdr, velocity, depth);
        replaced = true;
    }
    // Group by kind, shader, mesh, and shadows, so each group becomes one indirect draw.
    using GroupKey = std::tuple<size_t, uint32_t, uint32_t, bool, bool, uint64_t>;
    std::vector<std::pair<GroupKey, uint32_t>> order;
    order.reserve(scene.instances.size());
    for (const RenderScene::Instance& instance : scene.instances) {
        order.emplace_back(
            GroupKey(kind(instance.material, instance.world).index(),
                     material_shaders[instance.material], instance.mesh, instance.casts_shadows,
                     instance.only_shadow, is_deformed(instance) ? instance.id : 0),
            static_cast<uint32_t>(order.size()));
    }
    std::sort(order.begin(), order.end());
    std::vector<RenderScene::Instance> sorted;
    sorted.reserve(order.size());
    for (const auto& [key, index] : order) sorted.push_back(scene.instances[index]);

    const glm::vec3 eye_place(scene.camera_world[3]);
    const float pixels_at_one_meter =
        0.5f * static_cast<float>(height) / std::tan(glm::radians(scene.camera.fov) * 0.5f);
    const float allowed_error = scene.draws_all ? 0.0f : options.level_error;
    const float error_per_meter = allowed_error / pixels_at_one_meter;
    // Glass that bends light enlarges every dent.
    const auto levels_of = [&](uint32_t mesh, uint32_t material) {
        return bends_light(scene.materials[material]) ? std::span<const MeshLevel>()
                                                      : std::span(ranges[mesh].levels);
    };
    std::vector<CopyStore::Field> fields;
    fields.reserve(scene.copies.size());
    for (const RenderScene::CopiedMesh& entry : scene.copies) {
        CopyStore::Field& field = fields.emplace_back();
        field.tiles = entry.places;
        field.world = entry.world;
        field.bounds = ranges[entry.mesh].bounds;
        field.material = entry.material;
        field.decals = entry.decals;
        field.see_through = kind(entry.material, entry.world).layer == kSeeThrough;
        const std::span<const MeshLevel> levels = levels_of(entry.mesh, entry.material);
        field.levels.assign(levels.begin(), levels.end());
        field.slides = ranges[entry.mesh].slides;
        field.reach = scene.materials[entry.material].reach;
        field.least = entry.min_distance;
        field.most = entry.max_distance;
        // See-through things have an order, and no single pixels.
        if (!field.see_through) field.margin = 0.5f * entry.dissolve;
        if (const Cover* cover = entry.places->cover()) {
            field.fades = 0.3f * entry.max_distance;
            const auto found =
                std::find(uploaded_terrains.begin(), uploaded_terrains.end(), cover->terrain);
            field.ground = terrain_starts[static_cast<size_t>(found - uploaded_terrains.begin())];
        }
    }
    replaced = copies.start_frame(commands, std::move(fields),
                                  {eye_place, pixels_at_one_meter, allowed_error, !scene.draws_all,
                                   // Still pictures are exact.
                                   !hurry},
                                  heights, hurry) ||
               replaced;
    known.clear();

    // What is drawn together.
    struct Group {
        nvrhi::DrawIndexedIndirectArguments draw;  // of all its instances
        DrawKind kind;
        uint32_t shader = 0;
        bool casts_shadows = true;
        bool animated = false;
        std::span<const MeshLevel> levels;
        std::optional<size_t> field = std::nullopt;  // of copies
        const RenderScene::CopiedMesh* copies = nullptr;
        const RenderScene::Ground* ground = nullptr;
        bool only_probes = false;
        bool only_shadow = false;
        bool shades_probes = false;  // has a shadow in the maps that only probes use
        int first_mirror = -1;       // that all of it is a part of, for copies and landscapes
        float distance = 0.0f;       // from the camera to the nearest one
        Bounds around{glm::vec3(INFINITY), glm::vec3(-INFINITY)};  // all of them, but not copies
        std::optional<Bounds> box = std::nullopt;    // fits better, for land that only probes see
        std::optional<size_t> range = std::nullopt;  // of a mesh that keeps its shape
        float reach = 0.0f;                          // how far materials move its vertices
        uint32_t mesh = 0;       // the number of its range, which stays the same
        uint32_t missing = 0;    // better levels that are not on the GPU yet
        uint64_t look = 0;       // of copies: what they all have in common in a shadow map
        uint64_t calm_look = 0;  // the same without wind
    };
    std::vector<Group> groups;

    // How many levels simpler than the whole mesh an instance is drawn for the camera.
    std::vector<uint8_t> levels;
    // For each instance, kSlides if its vertices slide from one level to the next, or 0.
    std::vector<uint32_t> slides;
    // The same for any place that something is seen from. A shadow has the level of its surface, or
    // a simpler one, so that they fit together. If there is no room for the right levels, shadows
    // must not ask for them: they would change whenever a better one comes or goes.
    const auto level_from = [&](std::span<const MeshLevel> mesh, uint32_t instance, glm::vec3 from,
                                float error, float scale) {
        const Sphere& sphere = known.spheres()[instance];
        const float away = glm::distance(sphere.center, from) + error - sphere.radius;
        const float allowed =
            scale * allowed_error * away / (pixels_at_one_meter * known.scales()[instance]);
        return static_cast<uint8_t>(level_for(mesh, allowed));
    };
    const auto level_of = [&](std::span<const MeshLevel> mesh, uint32_t instance) {
        return level_from(mesh, instance, eye_place, 0.0f, 1.0f);
    };
    Bounds casters{glm::vec3(INFINITY), glm::vec3(-INFINITY)};
    const auto add_caster = [&](const Bounds& bounds) {
        casters.low = glm::min(casters.low, bounds.low);
        casters.high = glm::max(casters.high, bounds.high);
    };

    std::vector<nvrhi::DrawIndexedIndirectArguments> arguments;
    std::vector<DeformJob> jobs;
    std::vector<glm::mat4> binds;
    std::vector<float> all_weights;  // of blend shapes
    uint32_t next_vertex = meshes.room_begins();
    // Returns where the deformed vertices will be.
    const auto add_job = [&](const MeshRange& mesh, const Deformation& to) {
        const uint32_t target = next_vertex;
        DeformJob& job = jobs.emplace_back(
            DeformJob{static_cast<uint32_t>(mesh.first_vertex), target, mesh.vertex_count});
        if (to.pose != nullptr) {
            job.first_skin = mesh.first_skin;
            job.first_bind = static_cast<uint32_t>(binds.size());
            binds.insert(binds.end(), to.pose->begin(), to.pose->end());
        }
        if (to.shapes != nullptr) {
            job.first_shape = mesh.first_shape;
            job.first_weight = static_cast<uint32_t>(all_weights.size());
            all_weights.insert(all_weights.end(), to.shapes->begin(), to.shapes->end());
        }
        next_vertex += mesh.vertex_count;
        return target;
    };
    const auto draw_of = [](const MeshRange& mesh, uint32_t first_instance, uint32_t count) {
        nvrhi::DrawIndexedIndirectArguments draw;
        draw.indexCount = mesh.index_count;
        draw.instanceCount = count;
        draw.startIndexLocation = mesh.first_index;
        draw.baseVertexLocation = mesh.first_vertex;
        draw.startInstanceLocation = first_instance;
        return draw;
    };
    const auto world_before = [&](uint64_t id, const glm::mat4& now) {
        const auto found = previous_worlds.find(id);
        return found != previous_worlds.end() ? found->second : now;
    };
    for (size_t i = 0; i < sorted.size(); ++i) {
        const RenderScene::Instance& instance = sorted[i];
        const MeshRange& mesh = ranges[instance.mesh];
        const TexturedMaterial& material = scene.materials[instance.material];
        uint32_t to_previous = 0;
        if (i == 0 || order[i - 1].first != order[i].first) {
            nvrhi::DrawIndexedIndirectArguments draw =
                draw_of(mesh, static_cast<uint32_t>(known.size()), 0);
            if (is_deformed(instance)) {
                const Deformation now{instance.pose, instance.shapes, mesh.id};
                const uint32_t target = add_job(mesh, now);
                draw.baseVertexLocation = static_cast<int32_t>(target);
                const auto found = previous_deformations.find(instance.id);
                Deformation before = now;
                if (found != previous_deformations.end()) {
                    // The entity may have got another mesh.
                    if (found->second.mesh == mesh.id) before = found->second;
                } else if (instance.pose == nullptr && previous_worlds.contains(instance.id)) {
                    before = {nullptr, nullptr, mesh.id};
                }
                if (before != now) to_previous = add_job(mesh, before) - target;
            }
            Group group{draw,
                        kind(instance.material, instance.world),
                        material_shaders[instance.material],
                        instance.casts_shadows,
                        is_deformed(instance),
                        mesh.levels};
            if (!group.animated) group.range = instance.mesh;
            group.mesh = mesh.id;
            group.only_shadow = instance.only_shadow;
            group.missing = mesh.missing;
            // Those that are animated do not affect probes.
            group.shades_probes = instance.casts_shadows && !group.animated;
            group.distance = INFINITY;
            groups.push_back(group);
        }
        Group& group = groups.back();
        ++group.draw.instanceCount;
        const Bounds bounds = is_deformed(instance) ? deformed_bounds(instance, mesh.bounds,
                                                                      meshes.bones(instance.mesh))
                                                    : mesh.bounds;
        const Extent extent = extent_of(bounds, instance.world, material.reach);
        // Glass that bends light enlarges every dent.
        const bool stays = bends_light(material) || scene.draws_all;
        const bool is_whole = stays || !mesh.slides;
        const uint32_t index = known.add(
            {instance.world, world_before(instance.id, instance.world),
             glm::uvec4(
                 instance.material, to_previous,
                 (instance.decals ? 0u : 1u) + (stays ? 0 : 2 * first_error_code(mesh.levels)), 0)},
            extent.sphere, extent.scale);
        levels.push_back(stays ? uint8_t{0} : level_of(mesh.levels, index));
        slides.push_back(is_whole ? 0 : kSlides);
        group.reach = std::max(group.reach, material.reach);
        group.distance = std::min(group.distance, glm::distance(extent.sphere.center, eye_place));
        group.around.low = glm::min(group.around.low, extent.sphere.center - extent.sphere.radius);
        group.around.high =
            glm::max(group.around.high, extent.sphere.center + extent.sphere.radius);
        if (instance.casts_shadows) add_caster(extent.bounds);
    }

    for (size_t i = 0; i < scene.copies.size(); ++i) {
        const RenderScene::CopiedMesh& entry = scene.copies[i];
        Bounds bounds;
        float nearest = 0.0f;
        // What the camera is too far away from can still be next to light probes.
        const bool is_near = copies.bounds(i, bounds, nearest);
        if (!is_near && probe_volumes.empty()) continue;
        Group group{draw_of(ranges[entry.mesh], 0, 0),
                    kind(entry.material, entry.world),
                    material_shaders[entry.material],
                    entry.casts_shadows && is_near,
                    false,
                    levels_of(entry.mesh, entry.material)};
        // Only that shader can leave out pixels.
        if (entry.dissolve > 0.0f && group.kind.layer == kSolid) group.kind.layer = kCutout;
        group.only_probes = !is_near;
        group.only_shadow = entry.only_shadow;
        group.shades_probes = entry.casts_shadows;
        group.field = i;
        group.mesh = ranges[entry.mesh].id;
        group.copies = &entry;
        group.first_mirror = entry.mirror;
        group.distance = nearest;
        if (group.casts_shadows) add_caster(bounds);
        groups.push_back(group);
    }

    // The error of a patch is that of its worst point, and most of them are much better.
    constexpr float kGroundError = 2.0f;
    // Each patch has its own errors.
    std::deque<std::array<MeshLevel, Terrain::kSimplerPatches>> patch_levels;
    const auto add_patches = [&](const RenderScene::Ground& ground,
                                 const std::vector<Terrain::Place>& places, bool only_probes) {
        const Terrain& terrain = *ground.terrain;
        const auto found =
            std::find(uploaded_terrains.begin(), uploaded_terrains.end(), ground.terrain);
        const uint32_t start =
            terrain_starts[static_cast<size_t>(found - uploaded_terrains.begin())];
        const glm::mat4 before = world_before(ground.id, ground.world);
        const float reach = scene.materials[ground.material].reach;
        // A patch, or one of its blocks, whose triangles start at this number. Its errors are
        // divided by share.
        const auto add = [&](const Terrain::Place& place, const Terrain::Box& box,
                             const MeshRange& mesh, uint32_t first, float share) {
            const Extent extent = extent_of({box.low, box.high}, ground.world, reach);
            const uint32_t index =
                known.add({ground.world, before,
                           glm::uvec4(ground.material, place.x | place.z << 8 | place.size << 16,
                                      ground.decals ? 0 : 1, start + 1)},
                          extent.sphere, extent.scale);
            auto& own = patch_levels.emplace_back();
            for (size_t i = 0; i < own.size(); ++i) {
                own[i] = mesh.levels[i];
                own[i].error = terrain.patch(place).errors[i + 1] / share;
            }
            levels.push_back(level_of(own, index));
            slides.push_back(0);
            Group group{draw_of(mesh, index, 1),
                        kind(ground.material, ground.world),
                        material_shaders[ground.material],
                        ground.casts_shadows && !only_probes,
                        false,
                        own};
            group.draw.baseVertexLocation = static_cast<int32_t>(first);
            group.ground = &ground;
            group.only_probes = only_probes;
            group.shades_probes = ground.casts_shadows && only_probes;
            group.first_mirror = ground.mirror;
            group.distance = glm::distance(extent.sphere.center, eye_place);
            group.around = {extent.sphere.center - extent.sphere.radius,
                            extent.sphere.center + extent.sphere.radius};
            if (only_probes) group.box = extent.bounds;
            groups.push_back(group);
            if (group.casts_shadows) add_caster(extent.bounds);
        };
        for (const Terrain::Place& place : places) {
            const Terrain::Box whole = terrain.box(place);
            // Probes stand still in the middle of the land, so what is around them would need all
            // points of a patch that can be kilometers wide.
            const Bounds around = extent_of({whole.low, whole.high}, ground.world, reach).bounds;
            if (!only_probes ||
                !ProbeField::needs_blocks(probe_volumes, around,
                                          terrain.patch(place).errors[2] / kGroundError)) {
                add(place, whole, patch, 0, kGroundError);
                continue;
            }
            for (uint32_t z = 0; z < Terrain::kBlocks; ++z) {
                for (uint32_t x = 0; x < Terrain::kBlocks; ++x) {
                    const Terrain::Box part = terrain.block_box(place, x, z);
                    if (part.low.x == part.high.x || part.low.z == part.high.z) continue;
                    // The worst point can be right in front of a probe.
                    add(place, part, block, first_of_block(x, z), 1.0f);
                }
            }
        }
    };
    for (const RenderScene::Ground& ground : scene.grounds) {
        const glm::vec3 from(glm::inverse(ground.world) * scene.camera_world[3]);
        const Terrain::Box eye{from, from};
        add_patches(ground,
                    ground.terrain->choose_patches(
                        {&eye, 1}, kGroundError * allowed_error / pixels_at_one_meter),
                    false);
    }
    // Light probes do not follow the camera, and would take new pictures if the land around them
    // did.
    for (const RenderScene::Ground& ground : scene.grounds) {
        if (probe_volumes.empty()) break;
        std::vector<Terrain::Box> boxes;
        const glm::mat4 to_ground = glm::inverse(ground.world);
        for (const RenderScene::ProbeVolume& volume : probe_volumes) {
            Terrain::Box& around =
                boxes.emplace_back(Terrain::Box{glm::vec3(INFINITY), glm::vec3(-INFINITY)});
            for (int i = 0; i < 8; ++i) {
                const glm::vec3 side((i & 1) != 0 ? 0.5f : -0.5f, (i & 2) != 0 ? 0.5f : -0.5f,
                                     (i & 4) != 0 ? 0.5f : -0.5f);
                const glm::vec3 place(to_ground *
                                      glm::vec4(volume.center + side * volume.size, 1.0f));
                around.low = glm::min(around.low, place);
                around.high = glm::max(around.high, place);
            }
        }
        add_patches(ground, ground.terrain->choose_patches(boxes, ProbeField::kAllowedError), true);
    }
    previous_worlds.clear();
    previous_deformations.clear();
    if (options.antialiasing) {
        for (const RenderScene::Instance& instance : sorted) {
            if (instance.id == 0) continue;
            previous_worlds[instance.id] = instance.world;
            if (instance.pose == nullptr && instance.shapes == nullptr) continue;
            previous_deformations[instance.id] = {instance.pose, instance.shapes,
                                                  ranges[instance.mesh].id};
        }
        for (const RenderScene::Ground& ground : scene.grounds) {
            if (ground.id != 0) previous_worlds[ground.id] = ground.world;
        }
    }
    run_deform(jobs, binds, all_weights);
    // Draws with the same pipeline follow each other. Land comes last, because everything else
    // stands on it.
    const auto pipeline_order = [](const Group& group) {
        return std::tuple(group.kind.index(), group.ground != nullptr, group.shader);
    };
    std::stable_sort(groups.begin(), groups.end(), [&](const Group& a, const Group& b) {
        return pipeline_order(a) < pipeline_order(b);
    });
    // For the camera, near things come first, because the GPU can skip what is behind them.
    std::vector<const Group*> near_first;
    for (const Group& group : groups) {
        if (!group.only_probes && !group.only_shadow) near_first.push_back(&group);
    }
    std::stable_sort(near_first.begin(), near_first.end(), [&](const Group* a, const Group* b) {
        return std::pair(pipeline_order(*a), a->distance) <
               std::pair(pipeline_order(*b), b->distance);
    });

    // Adds draws of what a view can see of a group, one for each level. Returns how many. A light
    // can leave out what is out of its reach. Look changes with everything that is seen.
    std::vector<uint32_t> visible_entries;
    // What shows in a shadow map of each instance, apart from its level. Two that look the same
    // have the same number.
    std::vector<uint64_t> looks;
    const auto look_now = [&](uint32_t instance, size_t level) {
        return mix_hash(looks[instance], level);
    };
    std::vector<std::vector<CopyStore::Entry>> by_level;
    std::vector<CopyStore::Part> found_parts;
    // The copies of clusters that the CPU chooses from, by field and place in the file. Many views
    // can look at the same ones.
    std::unordered_map<uint64_t, std::vector<CopyStore::Shown>> copies_of_clusters;
    glm::vec4 eye_of_clusters(eye_place, 0.0f);
    const auto copies_in = [&](const CopyStore::Part& part,
                               const CullView& view) -> const std::vector<CopyStore::Shown>& {
        const glm::vec4 seen_from(view.eye, view.eye_error);
        if (seen_from != eye_of_clusters) copies_of_clusters.clear();
        eye_of_clusters = seen_from;
        const auto [entry, added] =
            copies_of_clusters.try_emplace(uint64_t{part.field} << 32 | part.first_in_file);
        if (added) {
            copies.for_each(part, view,
                            [&](const CopyStore::Shown& copy) { entry->second.push_back(copy); });
        }
        return entry->second;
    };
    const auto draw_level = [](const Group& group, size_t level) {
        nvrhi::DrawIndexedIndirectArguments draw = group.draw;
        if (level > 0) {
            draw.indexCount = group.levels[level - 1].index_count;
            draw.startIndexLocation = group.levels[level - 1].first_index;
        }
        return draw;
    };
    // Draws of single regions, and what they draw.
    std::vector<std::pair<nvrhi::DrawIndexedIndirectArguments, CopyStore::Entry>> region_draws;
    std::vector<ShownRegion> regions;
    const auto draw_region = [](const Group& group, const ShownRegion& region) {
        nvrhi::DrawIndexedIndirectArguments draw = group.draw;
        draw.indexCount = region.index_count;
        draw.startIndexLocation = region.first_index;
        draw.instanceCount = 1;
        return draw;
    };
    // Whether the regions of an instance have different levels, which are in regions then.
    // Level is that of the whole instance.
    const auto has_regions = [&](const Group& group, uint32_t instance, size_t level,
                                 const RegionView& from) {
        if (!group.range || slides[instance] == 0) return false;
        const MeshRange& mesh = ranges[*group.range];
        if (mesh.geometry == nullptr) return false;
        const uint32_t count = level == 0 ? mesh.index_count : mesh.levels[level - 1].index_count;
        if (count <= kFewIndices) return false;
        return find_regions(mesh, known.instances()[instance].world, group.reach, from, regions);
    };
    // Adds draws for what is in by_level and region_draws, and returns how many.
    const auto add_levels_of = [&](const Group& group) {
        uint32_t added = 0;
        for (auto& [draw, entry] : region_draws) {
            draw.startInstanceLocation = static_cast<uint32_t>(visible_entries.size() / 2);
            visible_entries.insert(visible_entries.end(), {entry.index, entry.field});
            arguments.push_back(draw);
            ++added;
        }
        region_draws.clear();
        for (size_t level = 0; level <= group.levels.size(); ++level) {
            if (by_level[level].empty()) continue;
            nvrhi::DrawIndexedIndirectArguments draw = draw_level(group, level);
            draw.startInstanceLocation = static_cast<uint32_t>(visible_entries.size() / 2);
            draw.instanceCount = static_cast<uint32_t>(by_level[level].size());
            for (const CopyStore::Entry entry : by_level[level]) {
                visible_entries.insert(visible_entries.end(), {entry.index, entry.field});
            }
            arguments.push_back(draw);
            ++added;
        }
        return added;
    };
    // With a list of what moves, this only adds what is in it, or only what is not.
    struct Only {
        const std::vector<bool>& moves;
        bool moving;
    };
    const auto add_visible = [&](const Group& group, const CullView& view,
                                 const CopyStore::Test* reaches, ShadowAtlas::Look* all_looks,
                                 const Only* only = nullptr) {
        if (by_level.size() <= group.levels.size()) by_level.resize(group.levels.size() + 1);
        for (std::vector<CopyStore::Entry>& list : by_level) list.clear();
        if (group.field) {
            ShadowAtlas::Look field_look;
            ShadowAtlas::Look* const look = all_looks != nullptr ? &field_look : nullptr;
            found_parts.clear();
            copies.find(*group.field, view, reaches, found_parts);
            for (const CopyStore::Part& part : found_parts) {
                for (const CopyStore::Shown& copy : copies_in(part, view)) {
                    if (!can_see(view, copy.sphere)) continue;
                    if (reaches != nullptr && !(*reaches)(copy.sphere, copy.sphere.radius)) {
                        continue;
                    }
                    CopyStore::Entry entry = copy.entry;
                    if (!group.levels.empty()) entry.index |= kSlides;
                    by_level[copy.level].push_back(entry);
                    if (look != nullptr) {
                        // The field also has the size, which can depend on the camera.
                        look->detail = mix_hash(mix_hash(look->detail, copy.id), copy.entry.field);
                        look->detail = mix_hash(look->detail, copy.level);
                    }
                }
                if (look != nullptr && part.varies_with_eye) {
                    look->detail = hash_bytes(look->detail, &view.eye, sizeof(view.eye));
                }
            }
            if (look != nullptr && !found_parts.empty()) all_looks->add(field_look);
        } else {
            const uint32_t first = group.draw.startInstanceLocation;
            for (uint32_t i = first; i < first + group.draw.instanceCount; ++i) {
                if (only != nullptr && only->moves[i] != only->moving) continue;
                ShadowAtlas::Look own;
                ShadowAtlas::Look* const look = all_looks != nullptr ? &own : nullptr;
                const Sphere& sphere = known.spheres()[i];
                if (!can_see(view, sphere)) continue;
                if (reaches != nullptr && !(*reaches)(sphere, sphere.radius)) continue;
                // The camera's own levels are known, and glass has special ones.
                const uint8_t level = view.eye_error > 0.0f
                                          ? level_from(group.levels, i, view.eye, view.eye_error,
                                                       meshes.error_scale())
                                          : levels[i];
                const float scale = view.is_shadow ? meshes.error_scale() : 1.0f;
                const RegionView from{view, error_per_meter * scale, [&](const Sphere& part) {
                                          return reaches == nullptr ||
                                                 (*reaches)(part, part.radius);
                                      }};
                if (has_regions(group, i, level, from)) {
                    if (look != nullptr) look->things = mix_hash(look->things, looks[i]);
                    for (size_t at = 0; at < regions.size(); ++at) {
                        const ShownRegion& region = regions[at];
                        if (look != nullptr) {
                            look->detail = mix_hash(look->detail, region.first_index);
                            look->detail = mix_hash(look->detail, group.missing + region.level);
                        }
                        // Neighbors are often next to each other in the buffer.
                        if (at > 0) {
                            const ShownRegion& last = regions[at - 1];
                            if (last.level == region.level && last.slides == region.slides &&
                                last.first_index + last.index_count == region.first_index) {
                                region_draws.back().first.indexCount += region.index_count;
                                continue;
                            }
                        }
                        region_draws.push_back(
                            {draw_region(group, region), {i | (region.slides ? kSlides : 0), 0}});
                    }
                    // Its vertices slide with every step of the eye.
                    if (look != nullptr) {
                        look->detail = hash_bytes(look->detail, &view.eye, sizeof(view.eye));
                        all_looks->add(own);
                    }
                    continue;
                }
                // A shadow slides with its surface, or it would fall on it. Shadow maps are kept
                // as long as nothing changes, so it matters whether any vertex is on its way.
                uint32_t is_sliding = slides[i];
                if (view.is_shadow && is_sliding != 0) {
                    const float farthest =
                        glm::distance(sphere.center, view.eye) + view.eye_error + sphere.radius;
                    const float allowed = from.per_meter * farthest / known.scales()[i];
                    if (level_for(group.levels, allowed / kSlideStart) == level) is_sliding = 0;
                }
                by_level[level].push_back({i | is_sliding, 0});
                if (look != nullptr && is_sliding != 0) {
                    look->detail = hash_bytes(look->detail, &view.eye, sizeof(view.eye));
                }
                if (look != nullptr) {
                    look->things = mix_hash(look->things, looks[i]);
                    look->detail = mix_hash(look->detail, group.missing + level);
                    all_looks->add(own);
                }
            }
        }
        return add_levels_of(group);
    };

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const glm::mat4 projection = glm::perspectiveRH_ZO(
        glm::radians(scene.camera.fov), aspect, scene.camera.far_plane, scene.camera.near_plane);
    CullView eye =
        camera_cull_view(projection * glm::inverse(scene.camera_world), scene.camera_world[3],
                         0.5f * static_cast<float>(height) * projection[1][1]);
    // Below water, everything far away has the color of the water, so it need not be drawn.
    if (const float reach = water ? water->reach(scene) : INFINITY;
        reach < scene.camera.far_plane) {
        const glm::vec3 back = glm::normalize(glm::vec3(scene.camera_world[2]));
        eye.planes[4] = glm::vec4(back, reach - glm::dot(back, eye.eye));
    }
    const auto add_batch = [&](std::vector<DrawBatch>& batches, const Group& group, size_t which,
                               uint32_t first, uint32_t count) {
        if (count == 0) return;
        if (batches.empty() || batches.back().kind != which ||
            batches.back().shader != group.shader) {
            batches.push_back({which, group.shader, {first, 0}});
        }
        batches.back().range.count += count;
    };
    const size_t see_through = DrawKind{kSeeThrough}.index();
    // Either the CPU finds out what the camera sees, or the GPU, which also leaves out what is
    // hidden. The CPU only gives it groups of copies then, and room for all of them.
    std::vector<HiddenCulling::Candidate> candidates;
    HiddenCulling::CopyWork copy_work;
    copy_work.eye = eye_place;
    copy_work.store = &copies;
    copy_work.seers.emplace_back(eye);
    uint32_t gpu_places = 0;
    // Adds draws and work for the groups of copies that were just found.
    const auto add_copies_for_gpu = [&](const Group& group, uint32_t view) {
        const uint32_t first_draw = static_cast<uint32_t>(arguments.size());
        size_t finest = SIZE_MAX;
        size_t coarsest = 0;
        for (const CopyStore::Part& part : found_parts) {
            finest = std::min<size_t>(finest, part.finest);
            coarsest = std::max<size_t>(coarsest, part.coarsest);
        }
        if (found_parts.empty()) return 0u;
        std::vector<uint32_t> counts(coarsest - finest + 1);
        for (const CopyStore::Part& part : found_parts) {
            copy_work.works.push_back(
                copies.work(part, first_draw + static_cast<uint32_t>(part.finest - finest), view));
            for (size_t level = part.finest; level <= part.coarsest; ++level) {
                counts[level - finest] += part.count;
            }
        }
        for (size_t i = 0; i < counts.size(); ++i) {
            nvrhi::DrawIndexedIndirectArguments draw = draw_level(group, finest + i);
            draw.startInstanceLocation = gpu_places;
            draw.instanceCount = counts[i];
            gpu_places += counts[i];
            arguments.push_back(draw);
        }
        return static_cast<uint32_t>(counts.size());
    };
    const auto add_for_gpu = [&](const Group& group) {
        const uint32_t first_draw = static_cast<uint32_t>(arguments.size());
        if (!group.field) {
            by_level.assign(std::max(by_level.size(), group.levels.size() + 1), {});
            std::vector<std::pair<uint32_t, ShownRegion>> near_regions;
            const uint32_t first = group.draw.startInstanceLocation;
            for (uint32_t i = first; i < first + group.draw.instanceCount; ++i) {
                if (!can_see(eye, known.spheres()[i])) continue;
                if (!has_regions(group, i, levels[i], {eye, error_per_meter, {}})) {
                    by_level[levels[i]].push_back({i | slides[i], 0});
                    continue;
                }
                for (const ShownRegion& region : regions) near_regions.emplace_back(i, region);
            }
            // The GPU skips what is behind something that it has already drawn.
            std::sort(near_regions.begin(), near_regions.end(), [](const auto& a, const auto& b) {
                return std::tuple(a.second.distance, a.first, a.second.first_index) <
                       std::tuple(b.second.distance, b.first, b.second.first_index);
            });
            const uint32_t is_see_through = group.kind.index() >= see_through ? 1u : 0u;
            for (const auto& [i, region] : near_regions) {
                candidates.push_back({glm::vec4(region.sphere.center, region.sphere.radius),
                                      i | (region.slides ? kSlides : 0),
                                      static_cast<uint32_t>(arguments.size()), is_see_through});
                nvrhi::DrawIndexedIndirectArguments draw = draw_region(group, region);
                draw.startInstanceLocation = gpu_places++;
                arguments.push_back(draw);
            }
            for (size_t level = 0; level <= group.levels.size(); ++level) {
                if (by_level[level].empty()) continue;
                for (const CopyStore::Entry entry : by_level[level]) {
                    const Sphere& sphere = known.spheres()[entry.index & ~kSlides];
                    candidates.push_back({glm::vec4(sphere.center, sphere.radius), entry.index,
                                          static_cast<uint32_t>(arguments.size()), is_see_through});
                }
                nvrhi::DrawIndexedIndirectArguments draw = draw_level(group, level);
                draw.startInstanceLocation = gpu_places;
                draw.instanceCount = static_cast<uint32_t>(by_level[level].size());
                gpu_places += draw.instanceCount;
                arguments.push_back(draw);
            }
        } else {
            found_parts.clear();
            copies.find(*group.field, eye, nullptr, found_parts);
            add_copies_for_gpu(group, 0);
        }
        add_batch(camera_draws, group, group.kind.index(), first_draw,
                  static_cast<uint32_t>(arguments.size()) - first_draw);
    };
    camera_draws.clear();
    late_draws = 0;
    // A still picture must not depend on the order in which the GPU finds things.
    if (!hurry && !scene.draws_all && !shows_wires && options.hidden_culling_from < UINT32_MAX) {
        for (const Group* group : near_first) add_for_gpu(*group);
        uint64_t most = 0;
        for (const nvrhi::DrawIndexedIndirectArguments& draw : arguments) {
            most += uint64_t{draw.instanceCount} * (draw.indexCount / 3);
        }
        if (most >= options.hidden_culling_from && !arguments.empty()) {
            late_draws = static_cast<uint32_t>(arguments.size());
            for (nvrhi::DrawIndexedIndirectArguments& draw : arguments) draw.instanceCount = 0;
            for (uint32_t i = 0; i < late_draws; ++i) {
                nvrhi::DrawIndexedIndirectArguments draw = arguments[i];
                draw.startInstanceLocation += gpu_places;
                arguments.push_back(draw);
            }
            gpu_places *= 2;
            copy_work.of_camera = copy_work.works.size();
        } else {
            arguments.clear();
            camera_draws.clear();
            candidates.clear();
            copy_work.works.clear();
            gpu_places = 0;
        }
    }
    if (late_draws == 0) {
        for (const Group* group : near_first) {
            const uint32_t first = static_cast<uint32_t>(arguments.size());
            const uint32_t added = add_visible(*group, eye, nullptr, nullptr);
            add_batch(camera_draws, *group, group->kind.index(), first, added);
        }
        shown_meshes = {static_cast<uint32_t>(visible_entries.size() / 2), 0};
        for (const nvrhi::DrawIndexedIndirectArguments& draw : arguments) {
            shown_meshes.triangles += draw.instanceCount * (draw.indexCount / 3);
        }
    }
    shows_glass = false;
    for (const DrawBatch& batch : camera_draws) shows_glass |= batch.kind >= see_through;
    if (shows_glass) {
        shows_glass = std::any_of(near_first.begin(), near_first.end(), [&](const Group* group) {
            if (group->field) return bends_light(scene.materials[group->copies->material]);
            const uint32_t first = group->draw.startInstanceLocation;
            for (uint32_t i = first; i < first + group->draw.instanceCount; ++i) {
                const uint32_t material = known.instances()[i].material.x;
                if (bends_light(scene.materials[material]) && can_see(eye, known.spheres()[i])) {
                    return true;
                }
            }
            return false;
        });
    }
    if (shows_glass && !glass) {
        make_glass();
        replaced = true;
    }
    if ((shows_glass || water || fluids) && !picture_copy) {
        picture_copy = std::make_unique<PictureCopy>(rhi, width, height);
        replaced = true;
    }
    // Glass can show what is on the other side of the line that splits the picture.
    if (shows_glass) seen_part = {0.0f, 1.0f};
    textures->start_frame(room_for_images(), hurry || !scene.streams);
    std::vector<GpuMaterial> gpu_materials;
    std::vector<GpuMaterial> lasting_materials;  // to find out whether something has changed
    for (const TexturedMaterial& material : scene.materials) {
        glm::uvec4 slots{};
        glm::uvec4 ids{};
        uint32_t agreement = TextureStore::kNone;
        for (size_t i = 0; i < material.textures.size(); ++i) {
            const TextureStore::Slots found = textures->slots(material.textures[i]);
            slots[static_cast<int>(i)] = found.image;
            ids[static_cast<int>(i)] = found.id;
            if (i == TexturedMaterial::kNormal) agreement = found.agreement;
        }
        const TextureStore::Slots weights = textures->slots(material.weights);
        gpu_materials.push_back(
            {glm::vec4(material.base_color, material.metallic),
             glm::vec4(material.emissive, material.roughness), slots,
             glm::vec4(material.normal_strength, material.tiling, material.waves,
                       material.wave_length),
             glm::vec4(material.opacity, material.cutoff, static_cast<float>(material.transparency),
                       material.double_sided ? 1.0f : 0.0f),
             glm::uvec4(material.layer_materials[0], material.layer_materials[1],
                        material.layer_materials[2], material.layer_materials[3]),
             glm::uvec4(weights.image, std::min(material.layers.size(), Material::kMaxLayers),
                        agreement, 0),
             surface_finish(material), material.custom_values});
        // The same image has another slot when more of it has arrived.
        GpuMaterial& lasting = lasting_materials.emplace_back(gpu_materials.back());
        lasting.textures = ids;
        lasting.layering.x = weights.id;
        lasting.layering.z = 0;
    }

    const auto sways = [&](uint32_t material) {
        const auto& custom = scene.materials[material].custom;
        return custom && custom->has_vertex();
    };
    const auto look_of = [&](uint32_t mesh, uint32_t index) {
        const uint64_t parts[] = {mesh == UINT32_MAX ? mesh : ranges[mesh].id, index};
        uint64_t look = hash_bytes(0, parts, sizeof(parts));
        const TexturedMaterial& material = scene.materials[index];
        if (material.transparency != Transparency::kNone || material.custom) {
            look = hash_bytes(look, &lasting_materials[index], sizeof(GpuMaterial));
        }
        return look;
    };
    // What can move vertices, or holes, although nothing in the scene changes. Only together with
    // a function for vertices: without one, holes that change never had new shadows.
    const auto follows_of = [&](uint32_t material) {
        CustomShader::Follows follows = scene.materials[material].custom->vertex_follows();
        if (scene.materials[material].transparency != Transparency::kNone) {
            const CustomShader::Follows& holes =
                scene.materials[material].custom->surface_follows();
            follows.time |= holes.time;
            follows.sun |= holes.sun;
            follows.camera |= holes.camera;
        }
        return follows;
    };
    const glm::vec3 sun_now(SkyPainter::constants(scene).sun);
    const glm::vec3 camera_now(scene.camera_world[3]);
    if (sun_now != followed_sun.place) followed_sun = {sun_now, frame_number};
    if (camera_now != followed_camera.place) followed_camera = {camera_now, frame_number};
    // Whether a shader has moved something within so many frames.
    const auto stirs = [&](uint32_t material, uint64_t frames) {
        if (!sways(material)) return false;
        const CustomShader::Follows follows = follows_of(material);
        return follows.time || (follows.sun && frame_number - followed_sun.moved < frames) ||
               (follows.camera && frame_number - followed_camera.moved < frames);
    };
    // Such as leaves in the wind.
    const auto look_in_wind = [&](uint64_t look, uint32_t material) {
        if (!sways(material)) return look;
        const CustomShader::Follows follows = follows_of(material);
        if (follows.time) look = hash_bytes(look, &scene.time, sizeof(scene.time));
        if (follows.sun) look = hash_bytes(look, &sun_now, sizeof(sun_now));
        if (follows.camera) look = hash_bytes(look, &camera_now, sizeof(camera_now));
        return look;
    };
    looks.assign(known.size(), 0);
    // Without the wind. The light around probes does not follow it, or they would never rest.
    std::vector<uint64_t> calm_looks(known.size(), 0);
    // Without where things are, and without what only moves their vertices.
    std::vector<uint64_t> resting_looks(known.size(), 0);
    // How far each thing can have moved since the last frame, in meters.
    std::vector<float> motions(known.size(), 0.0f);
    // Shaders do not say how fast they move vertices. Most sway back and forth over seconds, and
    // for those that are faster, no map waits for long.
    const auto motion_by_shader = [&](uint32_t material) {
        if (!sways(material)) return 0.0f;
        const float reach = scene.materials[material].reach;
        // It should have been set.
        if (reach <= 0.0f) return INFINITY;
        return reach * std::abs(static_cast<float>(scene.time) - last_time);  // in a second
    };
    // Shadow maps keep a copy of what stands still. What has moved lately will do so again.
    std::vector<bool> moves(known.size(), false);
    constexpr uint64_t kLately = 30;  // in frames
    for (size_t i = 0; i < sorted.size(); ++i) {
        const RenderScene::Instance& instance = sorted[i];
        if (!instance.casts_shadows) continue;
        uint64_t look = hash_bytes(look_of(instance.mesh, instance.material), &instance.world,
                                   sizeof(instance.world));
        if (instance.pose != nullptr) {
            look =
                hash_bytes(look, instance.pose->data(), instance.pose->size() * sizeof(glm::mat4));
        }
        if (instance.shapes != nullptr) {
            look =
                hash_bytes(look, instance.shapes->data(), instance.shapes->size() * sizeof(float));
        }
        calm_looks[i] = look;
        looks[i] = look_in_wind(look, instance.material);
        resting_looks[i] = looks[i];
        if (instance.id == 0) continue;
        const uint64_t parts[] = {instance.id, instance.mesh, instance.material};
        Caster& caster = casters_before[hash_bytes(0, parts, sizeof(parts))];
        const bool is_new = caster.look == 0;
        const bool is_same = caster.look == looks[i];
        const glm::mat4 world_then = is_new ? instance.world : caster.world;
        if (!is_new && caster.look != looks[i]) caster.moved = frame_number;
        caster.look = looks[i];
        caster.world = instance.world;
        caster.seen = frame_number;
        moves[i] = caster.moved && frame_number - *caster.moved < kLately;
        const Sphere& sphere = known.spheres()[i];
        if (!is_same) motions[i] = motion_by_shader(instance.material);
        // Rounding must not look like motion, or a map would wait forever.
        if (world_then != instance.world) {
            const glm::mat4 change = world_then * glm::inverse(instance.world);
            const glm::vec3 before(change * glm::vec4(sphere.center, 1.0f));
            float turned = 0.0f;  // at most, for each meter from the middle
            for (int axis = 0; axis < 3; ++axis) {
                glm::vec3 side(change[axis]);
                side[axis] -= 1.0f;
                turned += glm::dot(side, side);
            }
            // The sphere also has room for what the shader does, which already counts.
            const float radius = sphere.radius - scene.materials[instance.material].reach;
            motions[i] += glm::distance(before, sphere.center) + radius * std::sqrt(turned);
        }
        GpuMaterial resting = lasting_materials[instance.material];
        if (sways(instance.material)) resting.parameters = {};
        resting_looks[i] =
            hash_bytes(hash_bytes(0, parts, sizeof(parts)), &resting, sizeof(resting));
        // How far a pose or a shape moves something is not known.
        if (is_new || instance.pose != nullptr || instance.shapes != nullptr) {
            motions[i] = INFINITY;
        }
    }
    std::erase_if(casters_before,
                  [&](const auto& entry) { return entry.second.seen != frame_number; });
    for (Group& group : groups) {
        if (!group.casts_shadows) continue;
        if (group.copies != nullptr) {
            group.calm_look = look_of(group.copies->mesh, group.copies->material);
            group.look = look_in_wind(group.calm_look, group.copies->material);
        } else if (group.ground != nullptr) {
            const uint32_t index = group.draw.startInstanceLocation;
            const GpuInstance& instance = known.instances()[index];
            const uint64_t parts[] = {look_of(UINT32_MAX, instance.material.x),
                                      reinterpret_cast<uintptr_t>(group.ground->terrain.get()),
                                      instance.material.y};
            calm_looks[index] = hash_bytes(hash_bytes(0, parts, sizeof(parts)), &instance.world,
                                           sizeof(instance.world));
            looks[index] = look_in_wind(calm_looks[index], instance.material.x);
            resting_looks[index] = looks[index];
        }
    }
    const ProbeMaps probe_maps = share_probe_maps(probe_volumes);
    ShadowPlan shadows;
    shadows.lights.resize(scene.lights.size());
    if (casters.low.x <= casters.high.x) {
        shadows = plan_shadows(scene, aspect, casters, options.shadow_resolution,
                               pixels_at_one_meter, probe_volumes);
    }
    shadow_atlas->place(shadows);
    if (shadow_atlas->layers() > shadow_framebuffers.size()) {
        make_shadow_maps(shadow_atlas->layers());
        shadow_atlas->forget_contents();
        replaced = true;
    }
    shadow_draws.clear();
    shown_shadow_tiles.clear();
    shadows_wait = false;
    // The old map is good enough for a few frames if only the detail is different. All of them can
    // change at once, when everything gets simpler. Those that have waited for long go first.
    constexpr int kPatience = 8;     // in frames
    constexpr int kMostDetails = 4;  // in one frame
    int drawn_details = 0;
    bool draws_swaying = false;  // whether copies that sway are drawn in this frame
    const bool can_any_wait = !hurry && !copies.many_are_new();
    shown_mirror = nearest_mirror(scene, eye);
    // Whether something that a lamp lights can be in the picture.
    const auto shows_light_of = [&](const RenderScene::LightSource& source) {
        if (source.light.type == LightType::kDirectional || hurry) return true;
        const Sphere lit{source.position, source.light.range};
        if (shown_mirror < 0) return can_see(eye, lit);
        // A mirror can show what is beside the picture, but nothing looks larger in it.
        CullView all_around = eye;
        all_around.planes.fill(glm::vec4(0.0f));
        return can_see(all_around, lit);
    };
    // Those that the GPU counts the instances of.
    std::vector<uint32_t> gpu_draws;
    for (uint32_t i = 0; i < late_draws * 2; ++i) gpu_draws.push_back(i);
    for (size_t i = 0; i < shadows.views.size(); ++i) {
        shown_shadow_tiles.push_back(shadow_atlas->tile(i));
    }
    // Everything that is added from here on, so that it can be taken back.
    struct Mark {
        size_t draw, visible, work, seer, gpu_draw;
        uint32_t gpu_place;
    };
    const auto mark = [&] {
        return Mark{arguments.size(),       visible_entries.size(), copy_work.works.size(),
                    copy_work.seers.size(), gpu_draws.size(),       gpu_places};
    };
    const auto take_back = [&](const Mark& to) {
        arguments.resize(to.draw);
        visible_entries.resize(to.visible);
        copy_work.works.resize(to.work);
        copy_work.seers.resize(to.seer);
        gpu_draws.resize(to.gpu_draw);
        gpu_places = to.gpu_place;
    };
    // Where the things are that count as moving in a map.
    const auto area_of_moving = [&](size_t view, const CullView& seen, bool Group::*casts) {
        const uint32_t size = shadow_atlas->tile(view).size;
        ShadowAtlas::Area area;
        for (const Group& group : groups) {
            if (!(group.*casts)) continue;
            if (group.field) continue;
            const uint32_t first = group.draw.startInstanceLocation;
            for (uint32_t i = first; i < first + group.draw.instanceCount; ++i) {
                const Sphere& sphere = known.spheres()[i];
                if (!moves[i] || !can_see(seen, sphere)) continue;
                area.add(area_in_map(shadows.views[view], sphere, size));
            }
        }
        return area;
    };
    const std::vector<uint32_t> shared = share_directions(scene.lights);
    for (size_t light = 0; light < scene.lights.size(); ++light) {
        const ShadowPlan::LightViews& views = shadows.lights[light];
        if (views.count == 0 || shared[light] != light) continue;
        const RenderScene::LightSource& source = scene.lights[light];
        const bool directional = source.light.type == LightType::kDirectional;
        const CopyStore::Test reaches = [&](const Sphere& sphere, float) {
            return directional || glm::distance(sphere.center, source.position) <
                                      sphere.radius + source.light.range;
        };
        // Quick to find out, but it can change without a change in what the light shows. The levels
        // of meshes follow from the accuracy and from the eye of each view.
        const float accuracy[] = {meshes.error_scale(), allowed_error, pixels_at_one_meter};
        const uint64_t accuracy_look = hash_bytes(0, accuracy, sizeof(accuracy));
        ShadowAtlas::Nearby nearby{accuracy_look, copies.scene_version(),
                                   mix_hash(accuracy_look, copies.scene_version())};
        const RenderScene::Ground* ground = nullptr;
        for (const Group& group : groups) {
            if (!group.casts_shadows || group.field) continue;
            if (!reaches(sphere_of(group.around), 0.0f)) continue;
            const uint32_t first = group.draw.startInstanceLocation;
            for (uint32_t i = first; i < first + group.draw.instanceCount; ++i) {
                if (!reaches(known.spheres()[i], 0.0f)) continue;
                nearby.all = mix_hash(nearby.all, look_now(i, group.missing));
                nearby.resting =
                    mix_hash(mix_hash(nearby.resting, resting_looks[i]), group.missing);
                if (group.ground == nullptr) nearby.things = mix_hash(nearby.things, looks[i]);
            }
            // The camera decides which patches there are, but the landscape is the same.
            if (group.ground != nullptr && group.ground != ground) {
                ground = group.ground;
                const auto terrain = reinterpret_cast<uintptr_t>(ground->terrain.get());
                nearby.things = hash_bytes(mix_hash(nearby.things, terrain), &ground->world,
                                           sizeof(ground->world));
            }
        }
        // The light around probes must not depend on where the camera is, and they would never
        // rest. So their maps have the land that they see, and the same detail from anywhere.
        ShadowAtlas::Nearby around_probes{0, copies.scene_version(), 0};
        for (const Group& group : groups) {
            if (views.probe_count == 0) break;
            if (!group.shades_probes || group.field) continue;
            const uint32_t first = group.draw.startInstanceLocation;
            for (uint32_t i = first; i < first + group.draw.instanceCount; ++i) {
                around_probes.things = mix_hash(around_probes.things, calm_looks[i]);
                around_probes.all = mix_hash(around_probes.all, group.missing);
            }
        }
        around_probes.all = mix_hash(around_probes.all, around_probes.things);
        const int first_for_probes = views.first + views.count;
        for (int number = 0; number < views.probe_count; ++number) {
            const size_t view = static_cast<size_t>(first_for_probes + number);
            if (shadow_atlas->same_nearby(view, around_probes.all)) continue;
            CullView seen = shadow_cull_view(shadows.views[view], eye_place, source.position);
            const float texel = shadows.views[view].scale.x;
            const Bounds& box = probe_maps.boxes[static_cast<size_t>(number)];
            const auto to_box = [&](glm::vec3 place) {
                return glm::distance(place, glm::clamp(place, box.low, box.high));
            };
            CopiesInMap& in_map = copies_in_maps[{light, number}];
            if (in_map.scene_version != copies.scene_version() ||
                in_map.view_projection != shadows.views[view].view_projection ||
                in_map.fields.size() != copies.field_count()) {
                in_map = {copies.scene_version(), shadows.views[view].view_projection, {}};
                in_map.fields.resize(copies.field_count());
            }
            const Mark before = mark();
            ShadowDraw draw{static_cast<uint32_t>(view), {}};
            const auto add_casters = [&](bool moving, std::vector<DrawBatch>& batches) {
                ShadowAtlas::Look contents;
                for (const bool solid : {true, false}) {
                    for (const Group& group : groups) {
                        if (!group.shades_probes || (group.kind.layer == kSolid) != solid) continue;
                        if (group.field && moving) continue;
                        if (by_level.size() <= group.levels.size()) {
                            by_level.resize(group.levels.size() + 1);
                        }
                        for (std::vector<CopyStore::Entry>& list : by_level) list.clear();
                        if (group.field) {
                            CopiesInMap::Field& found = in_map.fields[*group.field];
                            const bool is_new = !std::exchange(found.is_known, true);
                            if (is_new) {
                                found.parts = copies.find_all(
                                    *group.field, [&](const Sphere& sphere, float largest) {
                                        return can_see_any(seen, sphere, largest);
                                    });
                            }
                            if (copies.hold(commands, found.parts) || is_new) {
                                found.copies.clear();
                                for (const CopyStore::Part& part : found.parts) {
                                    copies.for_each(part, to_box,
                                                    [&](const CopyStore::Shown& copy) {
                                                        if (can_see(seen, copy.sphere)) {
                                                            found.copies.push_back(copy);
                                                        }
                                                    });
                                }
                            }
                            uint64_t detail = 0;
                            for (const CopyStore::Shown& copy : found.copies) {
                                const size_t level = level_for(group.levels, texel / copy.scale);
                                by_level[level].push_back(copy.entry);
                                detail = mix_hash(detail, copy.id);
                            }
                            contents.add({0, detail});
                        } else {
                            const uint32_t first = group.draw.startInstanceLocation;
                            for (uint32_t i = first; i < first + group.draw.instanceCount; ++i) {
                                if (moves[i] != moving || !can_see(seen, known.spheres()[i])) {
                                    continue;
                                }
                                const size_t level =
                                    level_for(group.levels, texel / known.scales()[i]);
                                by_level[level].push_back({i, 0});
                                contents.add({calm_looks[i], group.missing + level});
                            }
                        }
                        const uint32_t first = static_cast<uint32_t>(arguments.size());
                        const uint32_t added = add_levels_of(group);
                        add_batch(batches, group, solid ? 0 : 1, first, added);
                        if (added > 0 && group.field) contents.add({group.calm_look, 0});
                    }
                }
                return contents;
            };
            // As below for what the camera sees.
            const ShadowAtlas::Look moving = add_casters(true, draw.moving);
            const Mark after_moving = mark();
            const ShadowAtlas::Look still = add_casters(false, draw.batches);
            const ShadowAtlas::Look contents{
                mix_hash(copies.scene_version(), still.things + moving.things),
                still.detail + moving.detail};
            if (shadow_atlas->look_at(view, around_probes, contents, false) ==
                ShadowAtlas::Change::kNone) {
                take_back(before);
                continue;
            }
            const ShadowAtlas::Area area = draw.moving.empty()
                                               ? ShadowAtlas::Area{}
                                               : area_of_moving(view, seen, &Group::shades_probes);
            const ShadowAtlas::Look rest{mix_hash(copies.scene_version(), still.things),
                                         still.detail};
            draw.refresh = shadow_atlas->refresh(view, rest, area);
            if (draw.refresh.start == ShadowAtlas::Start::kKept) {
                take_back(after_moving);
                draw.batches.clear();
            }
            shadow_draws.push_back(std::move(draw));
        }
        const int end = first_for_probes;
        // Wherever the camera goes, lamps that are out of sight, or on another planet, do not have
        // to look for copies again. Their light still reaches the probes.
        if (!shows_light_of(source)) {
            bool can_all_stay = true;
            for (int view = views.first; view < end; ++view) {
                can_all_stay &= shadow_atlas->can_stay(static_cast<size_t>(view), nearby.things);
            }
            if (can_all_stay) continue;
        }
        float motion_of_copies = 0.0f;
        for (const Group& group : groups) {
            if (!group.casts_shadows || !group.field) continue;
            // Each view of a light has the same eye, apart from those of the sun.
            const CullView from = shadow_cull_view(shadows.views[static_cast<size_t>(views.first)],
                                                   eye_place, source.position);
            const uint64_t look = copies.shadow_look(*group.field, from);
            if (look == 0) continue;
            nearby.all = mix_hash(mix_hash(nearby.all, group.look), look);
            nearby.resting = mix_hash(mix_hash(nearby.resting, group.calm_look), look);
            if (!stirs(group.copies->material, 1)) continue;
            motion_of_copies = std::max(motion_of_copies, motion_by_shader(group.copies->material));
        }
        for (size_t view = static_cast<size_t>(views.first); view < static_cast<size_t>(end);
             ++view) {
            CullView seen = shadow_cull_view(shadows.views[view], eye_place, source.position);
            const float texel = shadows.views[view].scale.x;
            const float error_of_maps = error_per_meter * meshes.error_scale();
            // Half a texel does not show either. Lamps have no single size for their texels.
            if (directional && error_of_maps > 0.0f) {
                seen.eye_error += 0.5f * texel / error_of_maps;
            }
            shadows.views[view].eye = glm::vec4(seen.eye, seen.eye_error);
            shadows.views[view].scale.w = error_of_maps;
            const uint64_t nearby_view = hash_bytes(nearby.all, &seen.eye, sizeof(seen.eye));
            if (shadow_atlas->same_nearby(view, nearby_view)) continue;
            const uint64_t resting_view = hash_bytes(nearby.resting, &seen.eye, sizeof(seen.eye));
            bool sways_later = false;
            if (directional && can_any_wait) {
                float motion = 0.0f;
                for (size_t i = 0; i < known.size(); ++i) {
                    if (motions[i] > motion && can_see(seen, known.spheres()[i])) {
                        motion = motions[i];
                    }
                }
                // Even slow things should not move in steps that can be seen.
                constexpr float kLongest = 0.06f;  // in seconds
                const float passed = std::abs(static_cast<float>(scene.time) - last_time);
                const auto at_least = [&](float moved) {
                    return moved > 0.0f ? std::max(moved, texel * passed / kLongest) : 0.0f;
                };
                // There are many copies, so not in all maps in the same frame. Those that are a
                // frame late do not meet again.
                const ShadowAtlas::Due due = shadow_atlas->follow(
                    view, resting_view, {at_least(motion), at_least(motion_of_copies)},
                    {texel, draws_swaying ? 1.25f * texel : texel});
                shadows_wait = shadows_wait || due != ShadowAtlas::Due::kAll;
                if (due == ShadowAtlas::Due::kNothing) continue;
                sways_later = due == ShadowAtlas::Due::kThings && motion_of_copies > 0.0f;
            }
            const int most = shadow_atlas->waited(view) < kPatience ? 1 : kMostDetails;
            const bool can_wait = can_any_wait && drawn_details >= most;
            if (can_wait && shadow_atlas->waits_again(view, nearby_view)) {
                shadows_wait = true;
                continue;
            }
            const Mark before = mark();
            const uint32_t seer = static_cast<uint32_t>(copy_work.seers.size());
            copy_work.seers.emplace_back(seen);
            ShadowDraw draw{static_cast<uint32_t>(view), {}};
            // Copies that come or go because the camera moves only change the detail.
            enum class Casters { kMoving, kSwaying, kStill };
            const auto add_casters = [&](Casters which, std::vector<DrawBatch>& batches) {
                const Only only{moves, which == Casters::kMoving};
                ShadowAtlas::Look contents;
                for (const bool solid : {true, false}) {
                    for (const Group& group : groups) {
                        if (!group.casts_shadows || (group.kind.layer == kSolid) != solid) continue;
                        const bool is_swaying =
                            group.field && stirs(group.copies->material, kLately);
                        if (is_swaying != (which == Casters::kSwaying)) continue;
                        if (group.field && which == Casters::kMoving) continue;
                        // Most of a large world is nowhere near.
                        if (!group.field && !can_see(seen, sphere_of(group.around))) continue;
                        const uint32_t first = static_cast<uint32_t>(arguments.size());
                        uint32_t added = 0;
                        if (late_draws > 0 && group.field) {
                            found_parts.clear();
                            copies.find(*group.field, seen, &reaches, found_parts);
                            added = add_copies_for_gpu(group, seer);
                            for (uint32_t i = first; i < first + added; ++i) {
                                arguments[i].instanceCount = 0;
                                gpu_draws.push_back(i);
                            }
                            uint64_t detail = 0;
                            for (const CopyStore::Part& part : found_parts) {
                                // Where the camera is can also decide which copies there are.
                                detail = mix_hash(mix_hash(detail, part.first_in_file), part.field);
                                if (part.varies) {
                                    detail = mix_hash(detail, copies.limits_look(*group.field));
                                }
                                if (part.varies_with_eye) {
                                    detail = hash_bytes(detail, &seen.eye, sizeof(seen.eye));
                                }
                                detail = mix_hash(detail, part.finest);
                            }
                            contents.add({0, detail});
                        } else {
                            added = add_visible(group, seen, &reaches, &contents, &only);
                        }
                        add_batch(batches, group, solid ? 0 : 1, first, added);
                        if (added > 0 && group.field) contents.add({group.look, 0});
                    }
                }
                return contents;
            };
            // What moves comes first, so that the rest can be taken back if there is a copy of it.
            const ShadowAtlas::Look moving = add_casters(Casters::kMoving, draw.moving);
            const Mark after_moving = mark();
            const ShadowAtlas::Look swaying = add_casters(Casters::kSwaying, draw.swaying);
            const Mark after_swaying = mark();
            sways_later = sways_later && !draw.swaying.empty();
            const ShadowAtlas::Look still = add_casters(Casters::kStill, draw.batches);
            // The same whether or not something still counts as moving.
            const ShadowAtlas::Look contents{
                mix_hash(copies.scene_version(), still.things + swaying.things + moving.things),
                still.detail + swaying.detail + moving.detail};
            const ShadowAtlas::Change change = shadow_atlas->look_at(
                view, {nearby_view, nearby.things, resting_view, sways_later}, contents, can_wait);
            drawn_details += change == ShadowAtlas::Change::kDetail ? 1 : 0;
            shadows_wait = shadows_wait || change == ShadowAtlas::Change::kWaits;
            if (change == ShadowAtlas::Change::kNone || change == ShadowAtlas::Change::kWaits) {
                take_back(before);
                continue;
            }
            const ShadowAtlas::Look rest{mix_hash(copies.scene_version(), still.things),
                                         still.detail};
            const ShadowAtlas::Area area = draw.moving.empty()
                                               ? ShadowAtlas::Area{}
                                               : area_of_moving(view, seen, &Group::casts_shadows);
            draw.refresh = shadow_atlas->refresh(view, rest, area, !draw.swaying.empty());
            if (draw.refresh.start == ShadowAtlas::Start::kKeptSwaying) {
                take_back(after_moving);
                draw.batches.clear();
                draw.swaying.clear();
            } else if (draw.refresh.start == ShadowAtlas::Start::kKept) {
                take_back(after_swaying);
                draw.batches.clear();
            }
            draws_swaying = draws_swaying || !draw.swaying.empty();
            shadow_draws.push_back(std::move(draw));
        }
    }

    // What light probes see depends on this and on the things below, and nothing else.
    std::string light_state;
    // Animated meshes receive bounced light, but do not affect it. They never stand still, so the
    // probes would never finish.
    // See-through surfaces hardly change the light around them.
    std::vector<SurroundingDraws::Surface> captured;
    std::vector<ProbeField::Thing> things;
    std::vector<bool> shown(known.size(), true);  // to probes and mirrors
    const auto fill = [&](SurroundingDraws::Copies& near, const std::vector<CopyStore::Part>& parts,
                          const CopyStore::Distance& distance, const CopyStore::Test& test) {
        near = {};
        for (const CopyStore::Part& part : parts) {
            const uint32_t first = static_cast<uint32_t>(near.all.size());
            copies.for_each(part, distance, [&](const CopyStore::Shown& copy) {
                if (!test(copy.sphere, copy.sphere.radius)) return;
                near.all.push_back(copy);
            });
            const uint32_t count = static_cast<uint32_t>(near.all.size()) - first;
            if (count > 0) near.groups.push_back({first, count, part.sphere, part.largest});
        }
    };
    const auto surface_of = [&](const Group& group) {
        SurroundingDraws::Surface surface{group.draw, group.levels};
        if (group.box) surface.box = &*group.box;
        if (group.range) {
            surface.parts = [this, mesh = *group.range](size_t level) {
                return meshes.parts(mesh, level);
            };
            surface.reach = group.reach;
        }
        return surface;
    };
    if (!probe_volumes.empty()) {
        const std::vector<Bounds> probe_reach = ProbeField::reach_of(probe_volumes);
        const CopyStore::Test seen_by_probes = [&](const Sphere& sphere, float largest) {
            return ProbeField::sees(probe_reach, sphere, largest);
        };
        // The light in a room must not change with the place of the camera, so distances are those
        // to the probes.
        const CopyStore::Distance to_probes = [&](glm::vec3 place) {
            float nearest = INFINITY;
            for (const RenderScene::ProbeVolume& volume : probe_volumes) {
                const glm::vec3 half_size = volume.size * 0.5f;
                nearest = std::min(nearest,
                                   glm::distance(place, glm::clamp(place, volume.center - half_size,
                                                                   volume.center + half_size)));
            }
            return nearest;
        };
        // Each thing knows how it looks. With one description of all materials, a small screen that
        // changes in every frame kept all probes from ever resting.
        std::vector<uint32_t> looks_to_probes;
        looks_to_probes.reserve(lasting_materials.size());
        for (const GpuMaterial& material : lasting_materials) {
            uint64_t look = hash_bytes(0, &material, sizeof(material));
            for (uint32_t i = 0; i < material.layering.y; ++i) {
                look = hash_bytes(look, &lasting_materials[material.layers[static_cast<int>(i)]],
                                  sizeof(GpuMaterial));
            }
            looks_to_probes.push_back(static_cast<uint32_t>(look));
        }
        const auto looks_of_copies = [&] {
            uint64_t all = 0;
            for (const Group& group : groups) {
                if (!group.field || near_probes->fields[*group.field].copies.all.empty()) continue;
                all = mix_hash(all, looks_to_probes[group.copies->material]);
            }
            return all;
        };
        const bool is_new = !near_probes || near_probes->scene_version != copies.scene_version() ||
                            near_probes->volumes != probe_volumes ||
                            near_probes->looks != looks_of_copies();
        if (is_new) {
            near_probes = NearProbes{copies.scene_version(), probe_volumes, 0, {}, nullptr};
            near_probes->fields.resize(copies.field_count());
            auto all = std::make_shared<ProbeField::Things>();
            for (const Group& group : groups) {
                if (!group.field || group.kind.layer == kSeeThrough || group.only_shadow) continue;
                // Too small to matter for light that comes from everywhere.
                if (group.copies->places->cover() != nullptr) continue;
                NearProbes::Field& near = near_probes->fields[*group.field];
                near.parts = copies.find_all(*group.field, seen_by_probes);
                fill(near.copies, near.parts, to_probes, seen_by_probes);
                for (const CopyStore::Shown& copy : near.copies.all) {
                    all->push_back({copies.world(copy), group.mesh,
                                    looks_to_probes[group.copies->material], copy.sphere});
                }
            }
            near_probes->things = std::move(all);
            near_probes->looks = looks_of_copies();
        }
        for (NearProbes::Field& near : near_probes->fields) {
            if (copies.hold(commands, near.parts)) {
                fill(near.copies, near.parts, to_probes, seen_by_probes);
            }
        }
        for (const Group& group : groups) {
            if (group.animated || group.kind.layer == kSeeThrough || group.only_shadow) continue;
            if (group.ground != nullptr && !group.only_probes) continue;
            if (group.field) {
                const NearProbes::Field& near = near_probes->fields[*group.field];
                if (near.copies.all.empty()) continue;
                captured.push_back({group.draw, group.levels, &near.copies});
                continue;
            }
            // Too small and far away for all probes.
            const Sphere around = sphere_of(group.around);
            if (!ProbeField::sees(probe_reach, around, around.radius)) continue;
            const uint32_t first = group.draw.startInstanceLocation;
            for (uint32_t i = first; i < first + group.draw.instanceCount; ++i) {
                const GpuInstance& instance = known.instances()[i];
                // Nothing else tells one patch from another.
                const uint32_t mesh = group.ground == nullptr
                                          ? group.mesh
                                          : instance.material.y ^ instance.material.w << 1;
                things.push_back({instance.world, mesh, looks_to_probes[instance.material.x],
                                  known.spheres()[i]});
            }
            captured.push_back(surface_of(group));
        }
        for (const RenderScene::LightSource& source : scene.lights) {
            // In a hurry, the result must not depend on what came before.
            if (!hurry && !matters_to(probe_volumes, source)) continue;
            const Light& l = source.light;
            for (const float value :
                 {static_cast<float>(l.type), l.color.r, l.color.g, l.color.b, l.intensity, l.range,
                  l.inner_angle, l.outer_angle, l.shadows ? 1.0f : 0.0f, source.position.x,
                  source.position.y, source.position.z, source.direction.x, source.direction.y,
                  source.direction.z, l.width, l.height}) {
                append_bytes(light_state, value);
            }
        }
        append_bytes(light_state, scene.environment);
        append_bytes(light_state, scene.sky_rotation);
        append_bytes(light_state, scene.sky.get());
    }
    if (probe_volumes.empty()) {
        near_probes.reset();
        copies_in_maps.clear();
    }
    replaced = probes->update(
                   commands, probe_volumes, std::move(things),
                   near_probes ? near_probes->things : std::make_shared<const ProbeField::Things>(),
                   std::move(light_state), hurry) ||
               replaced;
    probes->plan(captured, known, shown, glm::vec3(scene.camera_world[3]), hurry, arguments,
                 visible_entries);
    if (water) {
        replaced = water->update(commands, scene, eye, frame_number != first_frame) || replaced;
    }
    if (shown_mirror >= 0) {
        replaced = mirror->update(scene.mirrors[static_cast<size_t>(shown_mirror)]) || replaced;
        std::vector<SurroundingDraws::Surface> around;
        std::deque<SurroundingDraws::Copies> near_mirror;
        for (const Group& group : groups) {
            // The mirror itself is all around the middle, so it would hide everything else.
            if (group.kind.layer == kSeeThrough || group.only_probes || group.only_shadow) continue;
            if (group.first_mirror == shown_mirror) continue;
            const SurroundingDraws::Copies* near = nullptr;
            if (group.field) {
                const RenderScene::MirrorPlace& place =
                    scene.mirrors[static_cast<size_t>(shown_mirror)];
                const CopyStore::Test seen = [&](const Sphere& sphere, float largest) {
                    return LiveMirror::sees(place, sphere, largest);
                };
                std::vector<CopyStore::Part> found = copies.find_all(*group.field, seen);
                copies.hold(commands, found);
                fill(
                    near_mirror.emplace_back(), found,
                    [&](glm::vec3 copy) { return glm::distance(copy, eye_place); }, seen);
                near = &near_mirror.back();
            }
            around.push_back(surface_of(group));
            around.back().copies = near;
        }
        // Meshes with the same look can be a part of different mirrors.
        for (size_t i = 0; i < sorted.size(); ++i) {
            shown[i] = sorted[i].mirror != shown_mirror;
        }
        mirror->plan(around, known, shown, arguments, visible_entries);
    } else {
        replaced = mirror->update(std::nullopt) || replaced;
    }
    const bool focus = scene.camera.f_stop > 0.0f;
    const bool motion = scene.camera.shutter > 0.0f;
    replaced = replaced || focus != lens_focus || motion != lens_motion;
    lens_focus = focus;
    lens_motion = motion;
    textures->finish_frame();
    std::vector<GpuLight> gpu_lights;
    has_area_lights = false;
    std::vector<bool> has_shadow;
    for (const ShadowPlan::LightViews& views : shadows.lights)
        has_shadow.push_back(views.count > 0);
    const LightOrder light_order = group_lights(scene.lights, has_shadow);
    uint32_t numbered = 0;  // see shadow_tiles.glsl
    size_t next_group = 0;
    for (size_t place = 0; place < light_order.lights.size(); ++place) {
        const bool is_first = place == next_group;
        if (is_first) next_group += light_order.followers[place] + 1;
        const size_t i = light_order.lights[place];
        const auto& [light, position, direction, side, in_sky] = scene.lights[i];
        const bool is_numbered = is_first && has_shadow[i] && numbered < kMostNumberedLights;
        if (is_numbered) ++numbered;
        float light_size = light.radius;
        if (light.type == LightType::kDirectional) {
            light_size = std::tan(glm::radians(light.angle) * 0.5f);
        } else if (light.type == LightType::kArea) {
            // Shadows are as soft as those of a disk that is as large.
            has_area_lights = true;
            light_size = std::sqrt(light.width * light.height / std::numbers::pi_v<float>);
        }
        gpu_lights.push_back(
            {glm::vec4(position, light.range), glm::vec4(direction, static_cast<float>(light.type)),
             glm::vec4(light.color * light.intensity, light_order.followers[place]),
             glm::vec4(std::cos(glm::radians(light.inner_angle)),
                       std::cos(glm::radians(light.outer_angle)), in_sky ? 1.0f : 0.0f,
                       is_numbered ? static_cast<float>(numbered) : 0.0f),
             glm::vec4(side * light.width * 0.5f, light.height * 0.5f),
             glm::vec4(light_size, shadows.lights[i].first, shadows.lights[i].count,
                       shadows.lights[i].probes)});
    }

    replaced = shadow_tiles->make_room(numbered) || replaced;
    if (water) replaced = water->make_room(numbered) || replaced;

    // What the GPU fills in comes last.
    const uint32_t first_place = static_cast<uint32_t>((visible_entries.size() + 1) / 2);
    for (const uint32_t draw : gpu_draws) arguments[draw].startInstanceLocation += first_place;
    draws.upload(rhi, commands, arguments);
    replaced = instances.upload(rhi, commands, known.instances()) || replaced;
    const size_t places = (size_t{first_place} + gpu_places) * 2;
    replaced = visible.make_room(rhi, places, sizeof(uint32_t)) || replaced;
    if (!visible_entries.empty()) {
        commands->writeBuffer(visible.handle, visible_entries.data(),
                              visible_entries.size() * sizeof(uint32_t));
    }
    if (late_draws > 0) {
        hidden_culling->begin(commands, candidates, std::move(copy_work), late_draws, draws.handle,
                              visible.handle);
        shown_meshes = hidden_culling->shown();
    }
    replaced = materials.upload(rhi, commands, gpu_materials) || replaced;
    replaced = lights.upload(rhi, commands, gpu_lights) || replaced;
    const float zoom = 1.0f / std::tan(glm::radians(scene.camera.fov) * 0.5f);
    const LightGrid grid = build_light_grid(scene.lights, light_order, scene.camera_world,
                                            {zoom / aspect, zoom}, {width, height});
    replaced = light_sets.upload(rhi, commands, grid.bits) || replaced;

    std::vector<GpuDecal> gpu_decals;
    std::vector<Sphere> decal_spheres;
    for (const RenderScene::DecalPlace& decal : scene.decals) {
        const glm::mat3 axes(decal.world);
        const Sphere sphere{decal.world[3], 0.5f * std::sqrt(glm::dot(axes[0], axes[0]) +
                                                             glm::dot(axes[1], axes[1]) +
                                                             glm::dot(axes[2], axes[2]))};
        if (std::abs(glm::determinant(axes)) < 1e-12f || !can_see(eye, sphere)) continue;
        const glm::mat4 rows = glm::transpose(glm::inverse(decal.world));
        const float gone = std::cos(glm::radians(decal.angle));
        const float full = std::cos(glm::radians(decal.angle * 0.7f));
        gpu_decals.push_back({{rows[0], rows[1], rows[2]},
                              {full, gone, decal.opacity, 0.0f},
                              {decal.material, 0, 0, 0}});
        decal_spheres.push_back(sphere);
    }
    decal_count = static_cast<uint32_t>(gpu_decals.size());
    replaced = decals.upload(rhi, commands, gpu_decals) || replaced;
    const LightGrid decal_grid = build_sphere_grid(decal_spheres, scene.camera_world,
                                                   {zoom / aspect, zoom}, {width, height});
    replaced = decal_sets.upload(rhi, commands, decal_grid.bits) || replaced;
    if (!area_light_table.handle) {
        area_light_table.upload(
            rhi, commands, std::vector(std::begin(kAreaLightTable), std::end(kAreaLightTable)));
        replaced = true;
    }
    const std::vector<GpuSprite> gpu_sprites = sort_sprites(scene, eye);
    sprite_count = static_cast<uint32_t>(gpu_sprites.size());
    replaced = sprites.upload(rhi, commands, gpu_sprites) || replaced;
    replaced = quads.upload(rhi, commands, scene.ui) || replaced;
    replaced = shadow_views.upload(rhi, commands, shadows.views) || replaced;
    shown_shadows = std::move(shadows.views);
    const nvrhi::BufferHandle old_fragments = fragments;
    read_fragment_count();
    if (has_transparent() && fragments->getDesc().byteSize == kFragmentSize) {
        make_fragment_buffers(static_cast<uint32_t>(
            std::min<uint64_t>(uint64_t{width} * height * kFragmentsPerPixel + 1, kMaxFragments)));
    }
    replaced = replaced || fragments != old_fragments;
    quad_count = static_cast<uint32_t>(scene.ui.size());
    const nvrhi::TextureHandle old_glyphs = glyphs;
    if (scene.glyphs != nullptr) upload_glyphs(*scene.glyphs);
    if (replaced || glyphs != old_glyphs) bind();
}

// Uses what is known by now: how bright the picture was a few frames ago.
void Renderer::Impl::adapt_exposure_to(const RenderScene& scene) {
    if (!scene.auto_exposure) {
        auto_exposure.reset();
        return;
    }
    const std::optional<float> average = meter.read(frame_number);
    if (!average || !auto_exposure) return;
    const float target = adapted_exposure(*scene.auto_exposure, *average);
    auto_exposure =
        hurry ? target
              : adapt_exposure(*scene.auto_exposure, *auto_exposure, target, scene.frame_seconds);
}

void Renderer::Impl::paint_sky() {
    // A picture that is cut to, or that must not depend on those before it, needs all at once. The
    // other frames of a still show the same sky.
    const bool first = new_sky || frame_number == first_frame;
    sky_painter.run(commands, air, sky_maps,
                    first   ? SkyMaps::Repaint::kAll
                    : hurry ? SkyMaps::Repaint::kNothing
                            : SkyMaps::Repaint::kPart);
    new_sky = false;
}

nvrhi::GraphicsState Renderer::Impl::pass_state(PassIndex index) const {
    const Pass& pass = passes[index];
    nvrhi::GraphicsState state;
    state.pipeline = pass.pipeline;
    state.framebuffer = pass.framebuffer;
    if (index == kLighting && has_area_lights) state.pipeline = area_lighting_pipeline;
    if (index == kLighting && is_rich) {
        state.pipeline = rich->lighting_pipeline;
        state.framebuffer = rich->lighting;
    }
    if (index == kGbuffer && is_rich) state.framebuffer = rich->gbuffer;
    state.bindings = {pass.bindings};
    if (index == kGbuffer || index == kShadows || index == kTransparent) {
        state.bindings.push_back(textures->table());
        state.indexBuffer = {meshes.indices(), nvrhi::Format::R32_UINT, 0};
        state.indirectParams = draws.handle;
    }
    if (index == kTonemap || index == kUi) {
        const glm::vec2 low(corner);
        const glm::vec2 high = low + glm::vec2(output_width, output_height);
        state.viewport.addViewport(nvrhi::Viewport(low.x, high.x, low.y, high.y, 0.0f, 1.0f));
        // The right side adds the left one, and its UI is on both.
        state.viewport.addScissorRect({static_cast<int>(low.x), static_cast<int>(high.x),
                                       static_cast<int>(low.y), static_cast<int>(high.y)});
        return state;
    }
    const nvrhi::FramebufferInfoEx& size = pass.framebuffer->getFramebufferInfo();
    state.viewport.addViewport(
        nvrhi::Viewport(static_cast<float>(size.width), static_cast<float>(size.height)));
    state.viewport.addScissorRect(seen_area(size.width, size.height));
    return state;
}

// Expects the graphics state to be set.
void Renderer::Impl::draw_range(DrawRange range) {
    commands->drawIndexedIndirect(
        range.first * static_cast<uint32_t>(sizeof(nvrhi::DrawIndexedIndirectArguments)),
        range.count);
}

void Renderer::Impl::draw_shadows() {
    nvrhi::GraphicsState state = pass_state(kShadows);
    for (const auto& [view, batches, moving, swaying, refresh] : shadow_draws) {
        const ShadowAtlas::Tile& tile = shown_shadow_tiles[view];
        // A part of the tile, in the maps or in the copies.
        const auto copy = [&](nvrhi::ITexture* to, uint32_t to_layer, nvrhi::ITexture* from,
                              uint32_t from_layer, const ShadowAtlas::Area& area) {
            nvrhi::TextureSlice slice;
            slice.x = tile.x + area.low.x;
            slice.y = tile.y + area.low.y;
            slice.width = area.high.x - area.low.x;
            slice.height = area.high.y - area.low.y;
            nvrhi::TextureSlice source = slice;
            slice.arraySlice = to_layer;
            source.arraySlice = from_layer;
            commands->copyTexture(to, slice, from, source);
        };
        const auto draw_all = [&](const std::vector<DrawBatch>& list) {
            for (const DrawBatch& batch : list) {
                state.pipeline = shadow_pipeline(batch.kind == 0, batch.shader);
                commands->setGraphicsState(state);
                commands->setPushConstants(&view, sizeof(view));
                draw_range(batch.range);
            }
        };
        nvrhi::TextureHandle& kept = kept_shadows[tile.layer];
        nvrhi::TextureHandle& kept_with_swaying = kept_swaying_shadows[tile.layer];
        const auto keep = [&](nvrhi::TextureHandle& to, const char* name) {
            if (!to) {
                nvrhi::TextureDesc desc = shadow_maps->getDesc();
                desc.dimension = nvrhi::TextureDimension::Texture2D;
                desc.arraySize = 1;
                desc.debugName = name;
                to = create_texture(rhi, desc);
            }
            copy(to, 0, shadow_maps, tile.layer, {glm::uvec2(0), glm::uvec2(tile.size)});
        };
        const auto draw_rest = [&] {
            draw_all(swaying);
            if (refresh.keeps_swaying) keep(kept_with_swaying, "shadow maps without what moves");
            draw_all(moving);
        };
        state.framebuffer = shadow_framebuffers[tile.layer];
        const nvrhi::Viewport area(
            static_cast<float>(tile.x), static_cast<float>(tile.x + tile.size),
            static_cast<float>(tile.y), static_cast<float>(tile.y + tile.size), 0.0f, 1.0f);
        state.viewport = {};
        state.viewport.addViewportAndScissorRect(area);
        if (refresh.start == ShadowAtlas::Start::kKept ||
            refresh.start == ShadowAtlas::Start::kKeptSwaying) {
            if (refresh.area.empty()) continue;
            const bool is_first = refresh.start == ShadowAtlas::Start::kKept;
            copy(shadow_maps, tile.layer, is_first ? kept : kept_with_swaying, 0, refresh.area);
            const glm::ivec2 low = glm::uvec2(tile.x, tile.y) + refresh.area.low;
            const glm::ivec2 high = glm::uvec2(tile.x, tile.y) + refresh.area.high;
            state.viewport.scissorRects[0] = nvrhi::Rect(low.x, high.x, low.y, high.y);
            draw_rest();
            continue;
        }
        if (tile.size == static_cast<uint32_t>(options.shadow_resolution)) {
            commands->clearDepthStencilTexture(shadow_maps,
                                               nvrhi::TextureSubresourceSet(0, 1, tile.layer, 1),
                                               true, 0.0f, false, 0);
        } else {
            nvrhi::GraphicsState clear;
            clear.pipeline = shadow_clear_pipeline;
            clear.framebuffer = state.framebuffer;
            clear.viewport = state.viewport;
            commands->setGraphicsState(clear);
            commands->draw(nvrhi::DrawArguments().setVertexCount(3));
        }
        draw_all(batches);
        if (refresh.start == ShadowAtlas::Start::kEmptyAndKeep) {
            keep(kept, "shadow maps of what stands still");
        }
        draw_rest();
    }
}

void Renderer::Impl::draw_probes() {
    probes->render(commands, textures->table(), draws.handle);
}

void Renderer::Impl::draw_meshes() {
    const nvrhi::Color zero(0.0f);
    commands->clearTextureFloat(albedo, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(normal, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(surface_normal, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(velocity, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(hdr, nvrhi::AllSubresources, zero);
    commands->clearDepthStencilTexture(depth, nvrhi::AllSubresources, true, 0.0f, false, 0);
    // The passes for shadows also read it when nothing has a finish anymore.
    if (rich) commands->clearTextureFloat(rich->finish, nvrhi::AllSubresources, zero);
    if (is_rich) {
        // The lighting pass covers all of it, but llvmpipe blends it with what was there before.
        commands->clearTextureFloat(rich->skin_light, nvrhi::AllSubresources, zero);
    }

    if (shows_wires) {
        hidden_culling->forget();
        return draw_wires();
    }
    const auto draw_solid = [&](uint32_t first) {
        nvrhi::GraphicsState state = pass_state(kGbuffer);
        for (const DrawBatch& batch : camera_draws) {
            if (batch.kind >= DrawKind{kSeeThrough}.index()) break;
            state.pipeline = pipeline(batch.kind, batch.shader);
            commands->setGraphicsState(state);
            draw_range({first + batch.range.first, batch.range.count});
        }
    };
    if (late_draws == 0) {
        hidden_culling->forget();
        draw_solid(0);
        return;
    }
    hidden_culling->find_first(commands);
    draw_solid(0);
    hidden_culling->find_rest(commands, culling_view);
    draw_solid(late_draws);
}

void Renderer::Impl::draw_glass_back() {
    commands->clearTextureFloat(glass->back, nvrhi::AllSubresources, nvrhi::Color(0.0f));
    commands->clearDepthStencilTexture(glass->back_depth, nvrhi::AllSubresources, true, 0.0f, false,
                                       0);
    nvrhi::GraphicsState state = pass_state(kGbuffer);
    state.framebuffer = glass->framebuffer;
    for (const DrawBatch& batch : camera_draws) {
        if (batch.kind < DrawKind{kSeeThrough}.index()) continue;
        state.pipeline =
            glass_pipeline(static_cast<Facing>(batch.kind % kFacingCount), batch.shader);
        commands->setGraphicsState(state);
        draw_range({late_draws + batch.range.first, batch.range.count});
    }
}

void Renderer::Impl::draw_transparent() {
    if (shows_glass) draw_glass_back();
    commands->clearBufferUInt(fragment_heads, 0);
    nvrhi::GraphicsState state = pass_state(kTransparent);
    for (const DrawBatch& batch : camera_draws) {
        if (batch.kind < DrawKind{kSeeThrough}.index()) continue;
        state.pipeline = pipeline(batch.kind, batch.shader);
        commands->setGraphicsState(state);
        draw_range({late_draws + batch.range.first, batch.range.count});
    }
    nvrhi::BufferDesc desc;
    desc.debugName = "fragment count";
    desc.byteSize = sizeof(uint32_t);
    desc.cpuAccess = nvrhi::CpuAccessMode::Read;
    desc.initialState = nvrhi::ResourceStates::CopyDest;
    desc.keepInitialState = true;
    nvrhi::BufferHandle& counter = fragment_counts[frame_number % fragment_counts.size()];
    counter = create_buffer(rhi, desc);
    commands->copyBuffer(counter, 0, fragment_heads, 0, sizeof(uint32_t));
}

void Renderer::Impl::draw_fullscreen(PassIndex index) {
    nvrhi::GraphicsState state = pass_state(index);
    if (index == kTonemap) state.pipeline = picture_pipeline();
    commands->setGraphicsState(state);
    nvrhi::DrawArguments triangle;
    triangle.vertexCount = 3;
    commands->draw(triangle);
}

void Renderer::Impl::upload_glyphs(const GlyphAtlas& atlas) {
    if (glyphs->getDesc().height != atlas.height()) {
        glyphs = make_glyph_texture(atlas.height());
        glyph_version = 0;
    }
    if (glyph_version == atlas.version() + 1) return;
    commands->writeTexture(glyphs, 0, 0, atlas.pixels().data(), GlyphAtlas::kWidth);
    glyph_version = atlas.version() + 1;
}

// Draws one quad for each instance.
void Renderer::Impl::draw_quads(PassIndex index, uint32_t count) {
    if (count == 0) return;
    nvrhi::GraphicsState state = pass_state(index);
    state.bindings.push_back(textures->table());
    commands->setGraphicsState(state);
    nvrhi::DrawArguments arguments;
    arguments.vertexCount = 6;
    arguments.instanceCount = count;
    commands->draw(arguments);
}

RendererOptions renderer_options(const ProjectSettings& settings) {
    RendererOptions options;
    options.antialiasing = settings.antialiasing;
    options.reflections = settings.screen_reflections;
    options.picture_aspect = settings.picture_aspect;
    options.render_scale = settings.render_scale;
    options.shadow_resolution = settings.shadow_resolution;
    options.occlusion = settings.ambient_occlusion;
    options.probes = settings.bounced_light;
    return options;
}

Renderer::Renderer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Renderer::~Renderer() {
    impl_->rhi->waitForIdle();
}

Result<std::unique_ptr<Renderer>> Renderer::create(GpuDevice& device, uint32_t width,
                                                   uint32_t height,
                                                   const RendererOptions& options) {
    constexpr uint32_t kMaxSize = 16384;
    if (width == 0 || height == 0 || width > kMaxSize || height > kMaxSize) {
        return Error{"cannot render at " + std::to_string(width) + "x" + std::to_string(height),
                     "use a width and height from 1 to " + std::to_string(kMaxSize)};
    }
    auto impl =
        std::make_unique<Impl>(device, glm::uvec2(width, height),
                               picture_area(width, height, options.picture_aspect), options);
    impl->commands = impl->rhi->createCommandList();
    for (auto& query : impl->frames_in_flight) query = impl->rhi->createEventQuery();
    impl->make_targets();
    impl->make_texture_table();
    impl->make_passes();
    const bool complete =
        impl->hidden_culling->ready() && impl->probes->ready() && impl->mirror->ready() &&
        impl->shafts->ready() && impl->shadow_tiles->ready() && impl->sky_painter.ready() &&
        impl->lens.ready() && impl->meter.ready() && impl->bloom.ready() &&
        (!impl->temporal || impl->temporal->ready()) && impl->small_depth->ready() &&
        (!impl->reflections || impl->reflections->ready()) &&
        std::all_of(std::begin(impl->passes), std::end(impl->passes),
                    [](const Pass& pass) { return !pass.layout || pass.pipeline != nullptr; }) &&
        std::all_of(impl->pipelines.begin(), impl->pipelines.end(),
                    [](const auto& pipeline) { return pipeline != nullptr; });
    if (!complete || !impl->shadow_cutout_pipeline || !impl->shadow_clear_pipeline ||
        !impl->area_lighting_pipeline || !impl->sky_maps.ready()) {
        return Error{"cannot create a render pipeline on " + device.info().name,
                     "update the GPU driver"};
    }
    return std::unique_ptr<Renderer>(new Renderer(std::move(impl)));
}

void Renderer::render(const RenderScene& scene) {
    render_part(scene, render_left(scene));
    impl_->left_drawn = impl_->frame_number;
}

glm::vec2 Renderer::render_left(const RenderScene& scene) {
    Impl& r = *impl_;
    r.shows_left = false;
    if (!scene.comparison) return {0.0f, 1.0f};
    if (!r.left) {
        auto made = create(r.gpu, r.screen.x, r.screen.y, r.options);
        // This one was made in the same way, so there is only too little memory for two.
        if (!made.ok()) return {0.0f, 1.0f};
        r.left = std::move(made.value());
        r.left_is_new = true;
        if (r.hurry) r.left->impl_->begin_still();
    } else if (r.left_drawn != r.frame_number) {
        r.left->impl_->start_over();
    }
    r.shows_left = true;
    const Compare& compare = scene.comparison->settings;
    const float across = static_cast<float>(r.output_width);
    const float lean = 0.5f * std::abs(std::tan(glm::radians(compare.angle))) *
                       static_cast<float>(r.output_height) / across;
    // Blur and filters look at what is next to a pixel.
    const float more = lean + std::max(0.025f, 16.0f / across);
    r.left->render_part(*scene.comparison->left, {0.0f, std::min(compare.split + more, 1.0f)});
    return {std::max(compare.split - more, 0.0f), 1.0f};
}

void Renderer::render_part(const RenderScene& scene, glm::vec2 seen) {
    Impl& r = *impl_;
    r.seen_part = seen;
    if (scene.cut != r.cut) {
        r.cut = scene.cut;
        r.start_over();
    }
    if (scene.auto_exposure && !r.auto_exposure) {
        // How bright the first picture is, is only known once it is drawn.
        draw(scene);
        r.rhi->waitForIdle();
        const std::optional<float> average = r.meter.read(r.frame_number - 1);
        r.start_over();
        r.auto_exposure = average ? adapted_exposure(*scene.auto_exposure, *average) : 0.0f;
    }
    draw(scene);
}

void Renderer::draw(const RenderScene& scene) {
    Impl& r = *impl_;
    nvrhi::IEventQuery* finished = r.frames_in_flight[r.frame_number % r.frames_in_flight.size()];
    // Returns at once if the query was never used.
    r.rhi->waitEventQuery(finished);
    r.rhi->resetEventQuery(finished);
    const size_t slot = r.frame_number % r.frames_in_flight.size();
    if (r.frame_number >= r.frames_in_flight.size()) {
        float seconds = 0.0f;
        for (const Pass& pass : r.passes) seconds += r.rhi->getTimerQueryTime(pass.timers[slot]);
        r.gpu_ms = seconds * 1000.0f;
    }
    r.commands->open();
    if (r.frame_number == 0) {
        r.commands->clearTextureFloat(r.no_reflections, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        r.commands->clearTextureFloat(r.occlusion, nvrhi::AllSubresources, nvrhi::Color(1.0f));
        r.commands->clearTextureFloat(r.old_occlusion_history, nvrhi::AllSubresources,
                                      nvrhi::Color(0.0f));
        // The bars around the picture stay like this.
        r.commands->clearTextureFloat(r.final, nvrhi::AllSubresources,
                                      nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
    }
    const auto milliseconds_since = [](std::chrono::steady_clock::time_point start) {
        const auto passed = std::chrono::steady_clock::now() - start;
        return std::chrono::duration<float, std::milli>(passed).count();
    };
    const auto open_pass = [&](PassIndex index) {
        r.rhi->resetTimerQuery(r.passes[index].timers[slot]);
        r.commands->beginMarker(kPassNames[index]);
        r.commands->beginTimerQuery(r.passes[index].timers[slot]);
        return std::chrono::steady_clock::now();
    };
    const auto close_pass = [&](PassIndex index, std::chrono::steady_clock::time_point start) {
        r.commands->endTimerQuery(r.passes[index].timers[slot]);
        r.commands->endMarker();
        r.passes[index].cpu_ms = milliseconds_since(start);
    };
    const auto preparing = open_pass(kPrepare);
    r.adapt_exposure_to(scene);
    const bool sky_changed =
        scene.air ? r.sky_maps.show_painted(r.commands) : r.sky_maps.update(r.commands, scene.sky);
    r.new_sky = r.new_sky || (scene.air && sky_changed);
    r.choose_probes(scene);
    r.upload_scene(scene, sky_changed);
    const FrameConstants frame = r.frame_constants(scene);
    r.commands->writeBuffer(r.frame_buffer, &frame, sizeof(frame));
    close_pass(kPrepare, preparing);
    for (int i = kPrepare + 1; i < kSubmit; ++i) {
        const PassIndex index = static_cast<PassIndex>(i);
        const auto start = open_pass(index);
        // The first of those that need it.
        const bool traces = r.reflections && scene.screen_reflections;
        if (index == kOcclusion ? r.options.occlusion
                                : index == kReflections && traces && !r.options.occlusion) {
            r.small_depth->run(r.commands);
        }
        if (index == kFluid) {
            if (r.fluids) r.fluids->step(r.commands, scene);
            if (r.fluids && r.shows_water()) r.water->move_ripples(r.commands, scene, *r.fluids);
        } else if (index == kGbuffer) {
            r.draw_meshes();
            if (r.swarms)
                r.swarms->draw_solid(r.commands, r.pass_state(index).framebuffer, r.is_rich);
        } else if (index == kShadows) {
            r.draw_shadows();
        } else if (index == kSky) {
            if (scene.air) r.paint_sky();
        } else if (index == kProbes) {
            r.draw_probes();
        } else if (index == kMirror) {
            r.mirror->render(r.commands, r.textures->table(), r.draws.handle);
        } else if (index == kReflections) {
            if (traces) {
                r.reflections->run(r.commands);
            } else if (r.reflections) {
                r.reflections->clear(r.commands);
            }
        } else if (index == kShafts) {
            if (r.has_shafts) r.shafts->run(r.commands);
        } else if (index == kShadowTiles) {
            r.shadow_tiles->run(r.commands);
        } else if (index == kAntialiasing) {
            if (r.temporal) r.temporal->run(r.commands);
        } else if (index == kLens) {
            r.lens.run(r.commands);
        } else if (index == kBloom) {
            if (r.bloom_strength > 0.0f) r.bloom.run(r.commands);
        } else if (index == kExposure) {
            if (scene.auto_exposure) r.meter.measure(r.commands, r.frame_number);
        } else if (index == kUi) {
            r.draw_quads(index, r.quad_count);
        } else if (index == kParticles) {
            if (r.swarms) r.swarms->draw_glow(r.commands);
            r.draw_quads(index, r.sprite_count);
        } else if (index == kTransparent || index == kTransparentResolve) {
            if (r.has_transparent() && index == kTransparent) r.draw_transparent();
            if (r.has_transparent() && index == kTransparentResolve) r.draw_fullscreen(index);
        } else if (index == kSkin) {
            if (r.has_skin) r.draw_fullscreen(index);
        } else if (index == kPictureCopy) {
            if (r.shows_glass || r.shows_water() || r.shows_fluids())
                r.picture_copy->run(r.commands, r.hdr, !r.shows_glass && !r.shows_water());
        } else if (index == kWater) {
            if (r.shows_water()) r.water->render(r.commands, r.seen_area(r.width, r.height));
            if (r.shows_fluids()) {
                if (r.shows_water()) r.picture_copy->run(r.commands, r.hdr, true);
                r.fluid_surface->render(r.commands, *r.fluids, frame.camera_up_pixel_scale.w,
                                        scene.frame_seconds, r.seen_area(r.width, r.height),
                                        r.has_area_lights);
            }
            // For glass in front of the water.
            if ((r.shows_water() || r.shows_fluids()) && r.shows_glass) {
                r.picture_copy->run(r.commands, r.hdr);
            }
        } else if (r.options.occlusion || (index != kOcclusion && index != kOcclusionBlur)) {
            r.draw_fullscreen(index);
            if (index == kOcclusionBlur) {
                r.commands->copyTexture(r.old_occlusion_history, {}, r.occlusion_history, {});
            }
        }
        close_pass(index, start);
    }
    // Nothing for the GPU, but the last chance to begin a timer.
    close_pass(kSubmit, open_pass(kSubmit));
    const auto submitting = std::chrono::steady_clock::now();
    r.commands->close();
    r.rhi->executeCommandList(r.commands);
    r.rhi->setEventQuery(finished, nvrhi::CommandQueue::Graphics);
    ++r.frame_number;
    // Images may get larger after the first frames.
    const bool images_wait =
        r.textures->is_busy() || (r.frame_number <= kFirstFrames && r.textures->is_limited());
    const bool complete = r.probes->settled() && r.meshes.settled() && !images_wait;
    r.still_frames = complete && !r.shadows_wait ? r.still_frames + 1 : 0;
    while (!r.uploads.empty() &&
           r.uploads.front().frame + r.frames_in_flight.size() < r.frame_number) {
        r.uploads.pop_front();
    }
    r.rhi->runGarbageCollection();
    r.passes[kSubmit].cpu_ms = milliseconds_since(submitting);
}

void Renderer::render_still(const RenderScene& scene) {
    impl_->begin_still();
    if (impl_->left) impl_->left->impl_->begin_still();
    do {
        render(scene);
    } while (!settled() || (impl_->shows_left && !impl_->left->settled()));
    impl_->hurry = false;
    if (impl_->left) impl_->left->impl_->hurry = false;
}

bool Renderer::settled() const {
    const uint32_t needed = impl_->options.antialiasing ? kJitterCount : 1;
    return impl_->still_frames >= needed;
}

std::array<SideWork, 2> Renderer::work() const {
    std::array<SideWork, 2> sides{};
    float cpu_ms = 0.0f;
    for (const Pass& pass : impl_->passes) cpu_ms += pass.cpu_ms;
    sides[1] = {impl_->gpu_ms, impl_->shown_meshes.triangles, cpu_ms};
    if (impl_->shows_left) sides[0] = impl_->left->work()[1];
    return sides;
}

const Fluids* Renderer::fluids() const {
    return impl_->fluids.get();
}

uint32_t Renderer::drawn_shadow_maps() const {
    return static_cast<uint32_t>(impl_->shadow_draws.size());
}

uint32_t Renderer::shown_triangles() const {
    const std::array<SideWork, 2> sides = work();
    return sides[0].triangles + sides[1].triangles;
}

nvrhi::ITexture* Renderer::final_image() const {
    return impl_->final;
}

std::vector<std::string> Renderer::target_names() {
    return {"final", "hdr", "albedo", "normal", "occlusion", "velocity", "depth", "shadow_0"};
}

Result<Image> Renderer::capture(const std::string& target) {
    Impl& r = *impl_;
    if (target == "final") return r.gpu.read_texture(r.final);
    if (target == "hdr") return r.gpu.read_texture(r.temporal ? r.temporal->result() : r.hdr.Get());
    if (target == "albedo") return r.gpu.read_texture(r.albedo);
    if (target == "occlusion") return r.gpu.read_texture(r.occlusion);
    if (target == "velocity") return r.gpu.read_texture(r.velocity);
    if (target == "normal") return without_first_errors(r.gpu.read_texture(r.normal));
    if (target == "depth") {
        return in_meters(r.gpu.read_texture(r.depth), [&](float depth) {
            return perspective_distance(depth, r.camera.near_plane, r.camera.far_plane);
        });
    }
    const std::string shadow = "shadow_";
    for (size_t i = 0; i < r.shown_shadows.size(); ++i) {
        if (target != shadow + std::to_string(i)) continue;
        const glm::vec4 scale = r.shown_shadows[i].scale;
        const ShadowAtlas::Tile& tile = r.shown_shadow_tiles[i];
        Result<Image> layer = r.gpu.read_texture(r.shadow_maps, tile.layer);
        if (!layer.ok()) return layer;
        return in_meters(crop(layer.value(), tile.x, tile.y, tile.size, tile.size),
                         [&](float depth) {
                             return scale.z > 0.0f ? perspective_distance(depth, scale.y, scale.z)
                                                   : (1.0f - depth) * scale.y;
                         });
    }
    if (target.starts_with(shadow)) {
        return Error{
            "there is no shadow map \"" + target + "\"",
            "this frame has " + std::to_string(r.shown_shadows.size()) + ", counted from shadow_0"};
    }
    return Error{"there is no render target \"" + target + "\"", suggest(target, target_names())};
}

std::vector<PassTiming> Renderer::timings() {
    impl_->rhi->waitForIdle();
    std::vector<PassTiming> list;
    for (int i = 0; i < kPassCount; ++i) {
        const Pass& pass = impl_->passes[i];
        const size_t slot = (impl_->frame_number - 1) % pass.timers.size();
        const float seconds = impl_->rhi->getTimerQueryTime(pass.timers[slot]);
        list.push_back({kPassNames[i], seconds * 1000.0f, pass.cpu_ms});
    }
    if (impl_->shows_left) {
        const std::vector<PassTiming> left = impl_->left->timings();
        for (size_t i = 0; i < list.size(); ++i) {
            list[i].gpu_ms += left[i].gpu_ms;
            list[i].cpu_ms += left[i].cpu_ms;
        }
    }
    return list;
}

}  // namespace kiln
