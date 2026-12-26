#include "kiln/render/renderer.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <glm/gtc/matrix_transform.hpp>
#include <map>
#include <memory>
#include <numbers>
#include <span>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "kiln/assets/geometry.h"
#include "kiln/assets/levels.h"
#include "kiln/core/hash.h"
#include "kiln/core/text.h"
#include "kiln/render/compute_pass.h"
#include "kiln/render/culling.h"
#include "kiln/render/exposure_meter.h"
#include "kiln/render/hidden_culling.h"
#include "kiln/render/image_io.h"
#include "kiln/render/lens.h"
#include "kiln/render/light_grid.h"
#include "kiln/render/mirror.h"
#include "kiln/render/post_effects.h"
#include "kiln/render/probes.h"
#include "kiln/render/shaders.h"
#include "kiln/render/shadow_atlas.h"
#include "kiln/render/shadows.h"
#include "kiln/render/sky_maps.h"
#include "kiln/render/sky_painter.h"
#include "kiln/render/swarms.h"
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
};
struct GpuInstance {
    glm::mat4 world;
    glm::mat4 previous_world;
    // Index of the material, and how much further on in the vertices those of the last frame are.
    glm::uvec4 material;
};
struct DeformJob {
    uint32_t source;
    uint32_t target;
    uint32_t count;
    uint32_t first_skin;
    uint32_t first_bind;
};
struct GpuMaterial {
    glm::vec4 base_color_metallic;
    glm::vec4 emissive_roughness;
    glm::uvec4 textures;
    glm::vec4 scale;
    glm::vec4 transparency;
    glm::uvec4 layers;
    glm::uvec4 layering;  // image of the weights, and how many layers there are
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

constexpr uint32_t kMaxTextures = 4096;
constexpr uint32_t kNoTexture = 0xFFFFFFFF;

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
glm::vec4 surface_finish(const Material& material) {
    if (material.transparency == Transparency::kGlass) {
        return glm::vec4(material.refraction, material.thickness, 0.0f, 0.0f);
    }
    float detail = material.finish_roughness;
    if (material.finish == Finish::kSkin) detail = material.spread;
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

struct MeshRange {
    uint32_t index_count;
    uint32_t first_index;
    int32_t first_vertex;
    uint32_t vertex_count;
    int32_t first_skin;  // -1 if it cannot be deformed
    Bounds bounds;
    std::vector<MeshLevel> levels;
};

// A structured buffer that grows as needed.
struct GrowingBuffer {
    nvrhi::BufferDesc desc;
    nvrhi::BufferHandle handle;

    // Returns true if the buffer was replaced, so whatever refers to it must be rebuilt.
    template <typename T>
    bool upload(nvrhi::IDevice* device, nvrhi::ICommandList* commands, const std::vector<T>& data) {
        const uint64_t needed = std::max<size_t>(data.size(), 1) * sizeof(T);
        const bool grow = !handle || handle->getDesc().byteSize < needed;
        if (grow) {
            desc.byteSize = needed + needed / 2;
            desc.byteSize -= desc.byteSize % sizeof(T);
            handle = create_buffer(device, desc);
        }
        if (!data.empty()) commands->writeBuffer(handle, data.data(), data.size() * sizeof(T));
        return grow;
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
    kGbuffer,
    kShadows,
    kSky,
    kProbes,
    kMirror,
    kOcclusion,
    kOcclusionBlur,
    kReflections,
    kShafts,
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
    kPassCount
};
constexpr const char* kPassNames[kPassCount] = {"gbuffer",
                                                "shadows",
                                                "sky",
                                                "probes",
                                                "mirror",
                                                "occlusion",
                                                "occlusion blur",
                                                "reflections",
                                                "light shafts",
                                                "lighting",
                                                "skin",
                                                "picture copy",
                                                "water",
                                                "transparent",
                                                "transparent resolve",
                                                "particles",
                                                "antialiasing",
                                                "exposure",
                                                "lens",
                                                "bloom",
                                                "tonemap",
                                                "ui"};

// Passes that are not one draw with fixed inputs and outputs have their own class.
constexpr bool is_drawn_here(int pass) {
    return pass != kSky && pass != kProbes && pass != kMirror && pass != kReflections &&
           pass != kShafts && pass != kPictureCopy && pass != kWater && pass != kAntialiasing &&
           pass != kExposure && pass != kLens && pass != kBloom;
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
    uint32_t texture_slot(const std::shared_ptr<const Texture>& texture);
    void remove_unused_textures();
    void make_targets();
    // Leaves room for this many vertices of deformed meshes.
    void upload_meshes(const std::vector<std::shared_ptr<const Geometry>>& added, uint32_t room);
    void run_deform(const std::vector<DeformJob>& jobs, const std::vector<glm::mat4>& binds);
    void make_passes();
    void make_rich();
    void make_glass();
    // Pipelines with the shader of a game, given as an index into shown_shaders. Made when they are
    // first needed.
    nvrhi::IGraphicsPipeline* pipeline(size_t kind, uint32_t shader);
    nvrhi::IGraphicsPipeline* shadow_pipeline(bool solid, uint32_t shader);
    nvrhi::IGraphicsPipeline* glass_pipeline(Facing facing, uint32_t shader);
    nvrhi::IGraphicsPipeline* picture_pipeline();
    nvrhi::GraphicsPipelineHandle make_custom(nvrhi::GraphicsPipelineDesc desc, PassIndex pass,
                                              const std::vector<uint32_t>* vertex,
                                              const std::vector<uint32_t>* pixel);
    void bind();
    FrameConstants frame_constants(const RenderScene& scene);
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
    bool has_transparent() const {
        return !camera_draws.empty() && camera_draws.back().kind >= DrawKind{kSeeThrough}.index();
    }
    // The next picture is not mixed with those before.
    void start_over() {
        first_frame = frame_number;
        previous_worlds.clear();
        previous_poses.clear();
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
    nvrhi::TextureHandle velocity;
    nvrhi::TextureHandle hdr;
    nvrhi::TextureHandle final;

    nvrhi::BufferHandle frame_buffer;
    nvrhi::BufferHandle vertices;
    nvrhi::BufferHandle indices;
    // Images of materials, all bound at once. Images that go unused for a while are removed.
    struct MaterialTexture {
        nvrhi::TextureHandle handle;
        uint32_t slot = 0;
        uint64_t last_used = 0;  // frame
    };
    std::map<std::shared_ptr<const Texture>, MaterialTexture> textures;
    std::vector<uint32_t> free_slots;
    nvrhi::BindingLayoutHandle texture_layout;
    nvrhi::DescriptorTableHandle texture_table;
    nvrhi::SamplerHandle material_sampler;
    nvrhi::SamplerHandle picture_sampler;  // does not repeat the image
    uint64_t frame_number = 0;
    // Signaled when the GPU finishes a frame. The CPU never gets further ahead than this many.
    std::array<nvrhi::EventQueryHandle, ExposureMeter::kFrames> frames_in_flight;
    std::vector<MeshRange> meshes;
    // Room for the vertices of deformed meshes begins after those of all meshes.
    uint32_t static_vertices = 0;
    nvrhi::BufferHandle skins;
    GrowingBuffer poses{structured_buffer("poses", sizeof(glm::mat4)), {}};
    ComputePass deform;
    // By instance id, to know where the vertices were in the last frame.
    std::unordered_map<uint64_t, World::Pose> previous_poses;
    // The meshes on the GPU after the built-in ones. Kept to notice when the scene's list changes.
    std::vector<std::shared_ptr<const Geometry>> uploaded_meshes;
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
    // Null if turned off.
    std::unique_ptr<TemporalFilter> temporal;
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
    int shown_mirror = -1;           // index into the mirrors of the scene
    std::unique_ptr<LightShafts> shafts;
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
    uint32_t still_frames = 0;  // since the light probes last changed
    bool hurry = false;         // frames may take long
    std::unique_ptr<ProbeField> probes;
    uint64_t mesh_version = 0;              // counts the uploads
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
    };
    std::vector<ShadowDraw> shadow_draws;
    std::optional<ShadowAtlas> shadow_atlas;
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
         LayoutItem::StructuredBuffer_SRV(1), LayoutItem::PushConstants(0, sizeof(DeformJob))});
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
    velocity = make_target("velocity", nvrhi::Format::RG16_FLOAT);
    hdr = make_target("hdr", nvrhi::Format::RGBA16_FLOAT);
    final = make_target("final", nvrhi::Format::SRGBA8_UNORM, screen.x, screen.y);
    no_reflections = make_storage_texture(rhi, "no reflections", nvrhi::Format::RGBA16_FLOAT, 1, 1);
    if (!options.antialiasing) return;
    temporal = std::make_unique<TemporalFilter>(rhi, output_width, output_height);
    if (options.reflections) {
        reflections = std::make_unique<ScreenReflections>(rhi, width, height);
    }
}

void Renderer::Impl::make_texture_table() {
    nvrhi::BindlessLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::AllGraphics;
    layout.maxCapacity = kMaxTextures;
    layout.addRegisterSpace(nvrhi::BindingLayoutItem::Texture_SRV(0));
    texture_layout = rhi->createBindlessLayout(layout);
    texture_table = rhi->createDescriptorTable(texture_layout);
    for (uint32_t slot = kMaxTextures; slot > 0; --slot) free_slots.push_back(slot - 1);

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

uint32_t Renderer::Impl::texture_slot(const std::shared_ptr<const Texture>& texture) {
    if (texture == nullptr) return kNoTexture;
    const auto found = textures.find(texture);
    if (found != textures.end()) {
        found->second.last_used = frame_number;
        return found->second.slot;
    }
    if (free_slots.empty()) return kNoTexture;

    nvrhi::TextureDesc desc;
    desc.width = texture->width;
    desc.height = texture->height;
    desc.mipLevels = static_cast<uint32_t>(texture->levels.size());
    desc.format = is_color(texture->use) ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM;
    desc.debugName = "material image";
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    const nvrhi::TextureHandle handle = create_texture(rhi, desc);
    if (!handle) return kNoTexture;
    for (uint32_t level = 0; level < desc.mipLevels; ++level) {
        const size_t row = size_t{std::max(texture->width >> level, 1u)} * 4;
        commands->writeTexture(handle, 0, level, texture->levels[level].data(), row);
    }
    // Images in the table are not tracked, so they must be made readable by hand.
    commands->setTextureState(handle, nvrhi::AllSubresources,
                              nvrhi::ResourceStates::ShaderResource);
    commands->commitBarriers();
    const uint32_t slot = free_slots.back();
    free_slots.pop_back();
    rhi->writeDescriptorTable(texture_table, nvrhi::BindingSetItem::Texture_SRV(slot, handle));
    textures[texture] = {handle, slot, frame_number};
    return slot;
}

void Renderer::Impl::remove_unused_textures() {
    // Long enough that no frame still being drawn can use them.
    constexpr uint64_t kFramesToKeep = 300;
    for (auto entry = textures.begin(); entry != textures.end();) {
        if (entry->second.last_used + kFramesToKeep < frame_number) {
            free_slots.push_back(entry->second.slot);
            entry = textures.erase(entry);
        } else {
            ++entry;
        }
    }
}

void Renderer::Impl::upload_meshes(const std::vector<std::shared_ptr<const Geometry>>& added,
                                   uint32_t room) {
    Geometry all;
    std::vector<uint32_t> level_indices;
    meshes.clear();
    const auto add = [&](const Geometry& mesh) {
        Bounds bounds{glm::vec3(INFINITY), glm::vec3(-INFINITY)};
        for (const Vertex& vertex : mesh.vertices) {
            bounds.low = glm::min(bounds.low, vertex.position);
            bounds.high = glm::max(bounds.high, vertex.position);
        }
        meshes.push_back({static_cast<uint32_t>(mesh.indices.size()),
                          static_cast<uint32_t>(all.indices.size()),
                          static_cast<int32_t>(all.vertices.size()),
                          static_cast<uint32_t>(mesh.vertices.size()),
                          mesh.skin.empty() ? -1 : static_cast<int32_t>(all.skin.size()),
                          bounds,
                          {}});
        for (const Geometry::Level& level : mesh.levels) {
            meshes.back().levels.push_back({static_cast<uint32_t>(level.indices.size()),
                                            static_cast<uint32_t>(level_indices.size()),
                                            level.error});
            level_indices.insert(level_indices.end(), level.indices.begin(), level.indices.end());
        }
        all.skin.insert(all.skin.end(), mesh.skin.begin(), mesh.skin.end());
        all.vertices.insert(all.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
        all.indices.insert(all.indices.end(), mesh.indices.begin(), mesh.indices.end());
    };
    for (const std::string& name : builtin_meshes()) {
        Geometry mesh = make_builtin_mesh(name);
        add_levels(mesh);
        add(mesh);
    }
    for (const std::shared_ptr<const Geometry>& mesh : added) add(*mesh);
    // Behind the whole meshes, so that those stay next to each other.
    for (MeshRange& mesh : meshes) {
        for (MeshLevel& level : mesh.levels) {
            level.first_index += static_cast<uint32_t>(all.indices.size());
        }
    }
    all.indices.insert(all.indices.end(), level_indices.begin(), level_indices.end());
    nvrhi::BufferDesc vertex_desc = structured_buffer("vertices", sizeof(Vertex));
    static_vertices = static_cast<uint32_t>(all.vertices.size());
    vertex_desc.byteSize = (all.vertices.size() + room) * sizeof(Vertex);
    vertex_desc.canHaveUAVs = true;
    vertices = create_buffer(rhi, vertex_desc);
    nvrhi::BufferDesc index_desc;
    index_desc.debugName = "indices";
    index_desc.byteSize = all.indices.size() * sizeof(uint32_t);
    index_desc.isIndexBuffer = true;
    index_desc.initialState = nvrhi::ResourceStates::IndexBuffer;
    index_desc.keepInitialState = true;
    indices = create_buffer(rhi, index_desc);

    // Buffers cannot be empty.
    all.skin.resize(std::max<size_t>(all.skin.size(), 1));
    nvrhi::BufferDesc skin_desc = structured_buffer("skins", sizeof(VertexSkin));
    skin_desc.byteSize = all.skin.size() * sizeof(VertexSkin);
    skins = create_buffer(rhi, skin_desc);

    commands->writeBuffer(skins, all.skin.data(), skin_desc.byteSize);
    commands->writeBuffer(vertices, all.vertices.data(), all.vertices.size() * sizeof(Vertex));
    commands->writeBuffer(indices, all.indices.data(), index_desc.byteSize);
    uploaded_meshes = added;
    ++mesh_version;
}

void Renderer::Impl::make_passes() {
    nvrhi::BufferDesc constants;
    constants.debugName = "frame";
    constants.byteSize = sizeof(FrameConstants);
    constants.isConstantBuffer = true;
    constants.isVolatile = true;
    constants.maxVersions = 16;
    frame_buffer = create_buffer(rhi, constants);

    probes = std::make_unique<ProbeField>(rhi, texture_layout);
    mirror = std::make_unique<LiveMirror>(rhi, texture_layout);
    shafts = std::make_unique<LightShafts>(rhi, width, height);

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
        {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0),
         Item::StructuredBuffer_SRV(1), Item::StructuredBuffer_SRV(2),
         Item::StructuredBuffer_SRV(3), Item::StructuredBuffer_SRV(4),
         Item::StructuredBuffer_SRV(6), Item::Sampler(0)},
        {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(uint32_t)),
         Item::StructuredBuffer_SRV(0), Item::StructuredBuffer_SRV(1),
         Item::StructuredBuffer_SRV(2), Item::StructuredBuffer_SRV(5),
         Item::StructuredBuffer_SRV(6), Item::Sampler(0)},
        {},
        {},
        {},
        {Item::VolatileConstantBuffer(0), Item::Texture_SRV(0), Item::Texture_SRV(1)},
        {Item::VolatileConstantBuffer(0), Item::Texture_SRV(0), Item::Texture_SRV(1),
         Item::Texture_SRV(2)},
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
        nvrhi::FramebufferDesc().addColorAttachment(occlusion),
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
    };
    const ShaderCode none{};
    const ShaderCode fullscreen = shaders::fullscreen_vert();
    // clang-format off
    const ShaderCode code[kPassCount][2] = {
        {shaders::gbuffer_vert(), shaders::gbuffer_frag()},
        {shaders::shadow_vert(), none},
        {none, none},
        {none, none},
        {none, none},
        {fullscreen, shaders::occlusion_frag()},
        {fullscreen, shaders::occlusion_blur_frag()},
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
            desc.bindingLayouts.push_back(texture_layout);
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
        {Item::ConstantBuffer(0, frame_buffer), Item::StructuredBuffer_SRV(0, vertices),
         Item::StructuredBuffer_SRV(1, instances.handle),
         Item::StructuredBuffer_SRV(2, materials.handle),
         Item::StructuredBuffer_SRV(3, decals.handle),
         Item::StructuredBuffer_SRV(4, decal_sets.handle),
         Item::StructuredBuffer_SRV(6, visible.handle), Item::Sampler(0, material_sampler)},
        {Item::ConstantBuffer(0, frame_buffer), Item::PushConstants(1, sizeof(uint32_t)),
         Item::StructuredBuffer_SRV(0, vertices), Item::StructuredBuffer_SRV(1, instances.handle),
         Item::StructuredBuffer_SRV(2, materials.handle),
         Item::StructuredBuffer_SRV(5, shadow_views.handle),
         Item::StructuredBuffer_SRV(6, visible.handle), Item::Sampler(0, material_sampler)},
        {},
        {},
        {},
        {Item::ConstantBuffer(0, frame_buffer), Item::Texture_SRV(0, surface_normal),
         Item::Texture_SRV(1, depth)},
        {Item::ConstantBuffer(0, frame_buffer), Item::Texture_SRV(0, surface_normal),
         Item::Texture_SRV(1, depth), Item::Texture_SRV(2, raw_occlusion)},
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
         Item::StructuredBuffer_SRV(0, vertices),
         Item::StructuredBuffer_SRV(1, instances.handle),
         Item::StructuredBuffer_SRV(2, materials.handle),
         Item::StructuredBuffer_SRV(3, lights.handle),
         Item::Texture_SRV(4, shadow_maps),
         Item::StructuredBuffer_SRV(5, shadow_views.handle),
         Item::StructuredBuffer_SRV(6, visible.handle),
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
    if (reflections) reflections->bind({frame_buffer, normal, depth, velocity, picture});
    const ProbeField::Resources around{frame_buffer,
                                       vertices,
                                       indices,
                                       instances.handle,
                                       materials.handle,
                                       visible.handle,
                                       lights.handle,
                                       shadow_views.handle,
                                       shadow_maps,
                                       sky_maps.background(),
                                       sky_maps.reflection(),
                                       sky_maps.diffuse(),
                                       sky_painter.shade(),
                                       material_sampler,
                                       shadow_sampler,
                                       sky_maps.sampler()};
    probes->bind(around);
    mirror->bind(*probes, around);
    if (water) {
        water->bind(*probes, around,
                    {light_sets.handle, area_light_table.handle, mirror->result(), behind});
    }
    shafts->bind({frame_buffer, depth, lights.handle, shadow_maps, shadow_views.handle,
                  shadow_sampler, sky_painter.shade(), sky_maps.sampler()});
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
    if (had_clouds && air.clouds.x > 0.0f) air.cloud_step = air.cloud_move - clouds_before;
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
    for (size_t i = 0; i < probes->grids().size(); ++i) {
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
                                const std::vector<glm::mat4>& binds) {
    if (jobs.empty()) return;
    poses.upload(rhi, commands, binds);
    using Item = nvrhi::BindingSetItem;
    const nvrhi::BindingSetHandle bindings = deform.bind(
        {Item::StructuredBuffer_UAV(0, vertices), Item::StructuredBuffer_SRV(0, skins),
         Item::StructuredBuffer_SRV(1, poses.handle), Item::PushConstants(0, sizeof(DeformJob))});
    // Every job writes to its own place, so none has to wait for another.
    commands->setEnableUavBarriersForBuffer(vertices, false);
    for (const DeformJob& job : jobs)
        deform.run_groups(commands, bindings, (job.count + 63) / 64, job);
    commands->setEnableUavBarriersForBuffer(vertices, true);
}

void Renderer::Impl::upload_scene(const RenderScene& scene, bool sky_changed) {
    bool replaced = std::exchange(left_is_new, false) || sky_changed;
    if (meshes.empty() || uploaded_meshes != scene.meshes) {
        upload_meshes(scene.meshes, 0);
        replaced = true;
    }
    uint32_t room = 0;
    for (const RenderScene::Instance& instance : scene.instances) {
        // For this frame and the last one.
        if (instance.pose != nullptr) room += 2 * meshes[instance.mesh].vertex_count;
    }
    if ((uint64_t{static_vertices} + room) * sizeof(Vertex) > vertices->getDesc().byteSize) {
        upload_meshes(scene.meshes, room + room / 2);
        replaced = true;
    }
    const auto kind = [&](const RenderScene::Instance& instance) {
        return draw_kind(scene.materials[instance.material], instance.world);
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
    for (const RenderScene::Instance& instance : scene.instances) {
        const TexturedMaterial& material = scene.materials[instance.material];
        if (material.transparency == Transparency::kGlass) continue;
        if (material.finish == Finish::kPlain || material.finish_strength <= 0.0f) continue;
        is_rich = true;
        has_skin = has_skin || material.finish == Finish::kSkin;
    }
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
    if (!scene.waters.empty() && !water) {
        water = std::make_unique<WaterPass>(rhi, hdr, velocity, depth);
        replaced = true;
    }
    // Group by kind, shader, mesh, and shadows, so each group becomes one indirect draw.
    using GroupKey = std::tuple<size_t, uint32_t, uint32_t, bool, uint64_t>;
    std::vector<std::pair<GroupKey, uint32_t>> order;
    order.reserve(scene.instances.size());
    for (const RenderScene::Instance& instance : scene.instances) {
        order.emplace_back(
            GroupKey(kind(instance).index(), material_shaders[instance.material], instance.mesh,
                     instance.casts_shadows, instance.pose != nullptr ? instance.id : 0),
            static_cast<uint32_t>(order.size()));
    }
    std::sort(order.begin(), order.end());
    std::vector<RenderScene::Instance> sorted;
    sorted.reserve(order.size());
    for (const auto& [key, index] : order) sorted.push_back(scene.instances[index]);

    struct Group {
        nvrhi::DrawIndexedIndirectArguments draw;  // of all its instances
        DrawKind kind;
        uint32_t shader;
        bool casts_shadows;
        bool animated;
        std::span<const MeshLevel> levels;
    };
    std::vector<Group> groups;

    std::vector<GpuInstance> gpu_instances;
    std::vector<nvrhi::DrawIndexedIndirectArguments> arguments;
    std::vector<DeformJob> jobs;
    std::vector<glm::mat4> binds;
    uint32_t next_vertex = static_vertices;
    // Returns where the deformed vertices will be.
    const auto add_job = [&](const MeshRange& mesh, const World::Pose& pose) {
        const uint32_t target = next_vertex;
        jobs.push_back({static_cast<uint32_t>(mesh.first_vertex), target, mesh.vertex_count,
                        static_cast<uint32_t>(mesh.first_skin),
                        static_cast<uint32_t>(binds.size())});
        binds.insert(binds.end(), pose->begin(), pose->end());
        next_vertex += mesh.vertex_count;
        return target;
    };
    for (size_t i = 0; i < sorted.size(); ++i) {
        const RenderScene::Instance& instance = sorted[i];
        uint32_t to_previous = 0;
        if (i == 0 || order[i - 1].first != order[i].first) {
            const MeshRange& mesh = meshes[instance.mesh];
            nvrhi::DrawIndexedIndirectArguments draw;
            draw.indexCount = mesh.index_count;
            draw.instanceCount = 0;
            draw.startIndexLocation = mesh.first_index;
            draw.baseVertexLocation = mesh.first_vertex;
            draw.startInstanceLocation = static_cast<uint32_t>(i);
            if (instance.pose != nullptr) {
                const uint32_t target = add_job(mesh, instance.pose);
                draw.baseVertexLocation = static_cast<int32_t>(target);
                const auto before = previous_poses.find(instance.id);
                if (before != previous_poses.end() && before->second != instance.pose) {
                    to_previous = add_job(mesh, before->second) - target;
                }
            }
            groups.push_back({draw, kind(instance), material_shaders[instance.material],
                              instance.casts_shadows, instance.pose != nullptr,
                              meshes[instance.mesh].levels});
        }
        ++groups.back().draw.instanceCount;
        const auto previous = previous_worlds.find(instance.id);
        gpu_instances.push_back(
            {instance.world, previous != previous_worlds.end() ? previous->second : instance.world,
             glm::uvec4(instance.material, to_previous, instance.decals ? 0 : 1, 0)});
    }
    previous_worlds.clear();
    previous_poses.clear();
    if (options.antialiasing) {
        for (const RenderScene::Instance& instance : sorted) {
            if (instance.id != 0) previous_worlds[instance.id] = instance.world;
            if (instance.pose != nullptr) previous_poses[instance.id] = instance.pose;
        }
    }
    run_deform(jobs, binds);

    Bounds casters{glm::vec3(INFINITY), glm::vec3(-INFINITY)};
    std::vector<Sphere> spheres;
    spheres.reserve(sorted.size());
    // How many levels simpler than the whole mesh an instance is drawn. Shadows use the same one as
    // the camera, so that surfaces and their shadows fit together.
    std::vector<uint8_t> levels;
    levels.reserve(sorted.size());
    std::vector<float> scales;  // how much each instance is enlarged
    scales.reserve(sorted.size());
    const float pixels_at_one_meter =
        0.5f * static_cast<float>(height) / std::tan(glm::radians(scene.camera.fov) * 0.5f);
    const auto level_of = [&](const MeshRange& mesh, const Sphere& sphere, float scale) {
        const float away =
            glm::distance(sphere.center, glm::vec3(scene.camera_world[3])) - sphere.radius;
        const float error = scene.draws_all ? 0.0f : options.level_error;
        const float allowed = error * away / (pixels_at_one_meter * scale);
        return static_cast<uint8_t>(level_for(mesh.levels, allowed));
    };
    for (const RenderScene::Instance& instance : sorted) {
        const Bounds& bounds = meshes[instance.mesh].bounds;
        const glm::vec3 center(instance.world * glm::vec4((bounds.low + bounds.high) * 0.5f, 1.0f));
        glm::vec3 half_size = (bounds.high - bounds.low) * 0.5f;
        // An arm can reach outside the box that the mesh has at rest.
        if (instance.pose != nullptr) half_size += glm::length(half_size);
        const glm::vec3 axes[] = {instance.world[0], instance.world[1], instance.world[2]};
        const float scale =
            std::max({glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2])});
        const float moved = scene.materials[instance.material].reach;
        spheres.push_back({center, glm::length(half_size) * scale + moved});
        // Glass that bends light enlarges every dent.
        levels.push_back(bends_light(scene.materials[instance.material])
                             ? uint8_t{0}
                             : level_of(meshes[instance.mesh], spheres.back(), scale));
        scales.push_back(std::max(scale, 1e-6f));
        if (!instance.casts_shadows) continue;
        const glm::vec3 reach = glm::abs(axes[0]) * half_size.x + glm::abs(axes[1]) * half_size.y +
                                glm::abs(axes[2]) * half_size.z + moved;
        casters.low = glm::min(casters.low, center - reach);
        casters.high = glm::max(casters.high, center + reach);
    }
    // Adds draws of what a view can see of a group, one for each level. Returns how many.
    std::vector<uint32_t> visible_instances;
    std::vector<std::vector<uint32_t>> by_level;
    const auto add_visible = [&](const Group& group, const CullView& view,
                                 const std::vector<bool>* shown) {
        by_level.assign(group.levels.size() + 1, {});
        for (uint32_t i = 0; i < group.draw.instanceCount; ++i) {
            const uint32_t instance = group.draw.startInstanceLocation + i;
            if (shown != nullptr && !(*shown)[instance]) continue;
            if (can_see(view, spheres[instance])) by_level[levels[instance]].push_back(instance);
        }
        uint32_t added = 0;
        for (size_t level = 0; level < by_level.size(); ++level) {
            if (by_level[level].empty()) continue;
            nvrhi::DrawIndexedIndirectArguments draw = group.draw;
            if (level > 0) {
                draw.indexCount = group.levels[level - 1].index_count;
                draw.startIndexLocation = group.levels[level - 1].first_index;
            }
            draw.startInstanceLocation = static_cast<uint32_t>(visible_instances.size());
            draw.instanceCount = static_cast<uint32_t>(by_level[level].size());
            visible_instances.insert(visible_instances.end(), by_level[level].begin(),
                                     by_level[level].end());
            arguments.push_back(draw);
            ++added;
        }
        return added;
    };

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const glm::mat4 projection = glm::perspectiveRH_ZO(
        glm::radians(scene.camera.fov), aspect, scene.camera.far_plane, scene.camera.near_plane);
    const CullView eye =
        camera_cull_view(projection * glm::inverse(scene.camera_world), scene.camera_world[3],
                         0.5f * static_cast<float>(height) * projection[1][1]);
    // Draws with the same pipeline follow each other, because groups are sorted by it.
    const auto add_to = [&](std::vector<DrawBatch>& batches, const Group& group, size_t which,
                            const CullView& view, const std::vector<bool>* shown = nullptr) {
        const uint32_t next = static_cast<uint32_t>(arguments.size());
        const uint32_t added = add_visible(group, view, shown);
        if (added == 0) return;
        if (batches.empty() || batches.back().kind != which ||
            batches.back().shader != group.shader) {
            batches.push_back({which, group.shader, {next, 0}});
        }
        batches.back().range.count += added;
    };
    for (size_t i = 0; i < sorted.size() && !shows_glass; ++i) {
        shows_glass = bends_light(scene.materials[sorted[i].material]) && can_see(eye, spheres[i]);
    }
    if (shows_glass && !glass) {
        make_glass();
        replaced = true;
    }
    if ((shows_glass || water) && !picture_copy) {
        picture_copy = std::make_unique<PictureCopy>(rhi, width, height);
        replaced = true;
    }
    // Glass can show what is on the other side of the line that splits the picture.
    if (shows_glass) seen_part = {0.0f, 1.0f};
    camera_draws.clear();
    for (const Group& group : groups) add_to(camera_draws, group, group.kind.index(), eye);
    shown_meshes = {static_cast<uint32_t>(visible_instances.size()), 0};
    for (const nvrhi::DrawIndexedIndirectArguments& draw : arguments) {
        shown_meshes.triangles += draw.instanceCount * (draw.indexCount / 3);
    }
    std::vector<HiddenCulling::Candidate> candidates;
    // A still picture must not depend on the order in which the GPU finds things.
    if (!hurry && !scene.draws_all && shown_meshes.triangles >= options.hidden_culling_from &&
        !arguments.empty()) {
        candidates.reserve(visible_instances.size());
        const size_t see_through = DrawKind{kSeeThrough}.index();
        for (const DrawBatch& batch : camera_draws) {
            for (uint32_t i = batch.range.first; i < batch.range.first + batch.range.count; ++i) {
                nvrhi::DrawIndexedIndirectArguments& draw = arguments[i];
                for (uint32_t k = 0; k < draw.instanceCount; ++k) {
                    const uint32_t instance = visible_instances[draw.startInstanceLocation + k];
                    const Sphere& sphere = spheres[instance];
                    candidates.push_back({glm::vec4(sphere.center, sphere.radius), instance, i,
                                          batch.kind >= see_through ? 1u : 0u});
                }
                draw.instanceCount = 0;
            }
        }
    }
    late_draws = candidates.empty() ? 0 : static_cast<uint32_t>(arguments.size());
    if (late_draws > 0) {
        const uint32_t places = static_cast<uint32_t>(visible_instances.size());
        for (uint32_t i = 0; i < late_draws; ++i) {
            nvrhi::DrawIndexedIndirectArguments draw = arguments[i];
            draw.startInstanceLocation += places;
            arguments.push_back(draw);
        }
        visible_instances.resize(size_t{places} * 2);
    }
    std::vector<GpuMaterial> gpu_materials;
    for (const TexturedMaterial& material : scene.materials) {
        glm::uvec4 slots{};
        for (size_t i = 0; i < material.textures.size(); ++i) {
            slots[static_cast<int>(i)] = texture_slot(material.textures[i]);
        }
        gpu_materials.push_back(
            {glm::vec4(material.base_color, material.metallic),
             glm::vec4(material.emissive, material.roughness), slots,
             glm::vec4(material.normal_strength, material.tiling, material.waves,
                       material.wave_length),
             glm::vec4(material.opacity, material.cutoff, static_cast<float>(material.transparency),
                       material.double_sided ? 1.0f : 0.0f),
             glm::uvec4(material.layer_materials[0], material.layer_materials[1],
                        material.layer_materials[2], material.layer_materials[3]),
             glm::uvec4(texture_slot(material.weights),
                        std::min(material.layers.size(), Material::kMaxLayers), 0, 0),
             surface_finish(material), material.custom_values});
    }

    // What shows in a shadow map of each instance. Two that look the same have the same number.
    std::vector<uint64_t> looks(sorted.size(), 0);
    for (size_t i = 0; i < sorted.size(); ++i) {
        const RenderScene::Instance& instance = sorted[i];
        if (!instance.casts_shadows) continue;
        const uint64_t parts[] = {mesh_version, instance.mesh, levels[i], instance.material};
        uint64_t look = hash_bytes(hash_bytes(0, parts, sizeof(parts)), &instance.world,
                                   sizeof(instance.world));
        if (instance.pose != nullptr) {
            look =
                hash_bytes(look, instance.pose->data(), instance.pose->size() * sizeof(glm::mat4));
        }
        const TexturedMaterial& material = scene.materials[instance.material];
        if (material.transparency != Transparency::kNone || material.custom) {
            look = hash_bytes(look, &gpu_materials[instance.material], sizeof(GpuMaterial));
        }
        // Such as leaves in the wind.
        if (material.custom && material.custom->has_vertex()) {
            look = hash_bytes(look, &scene.time, sizeof(scene.time));
        }
        looks[i] = look;
    }
    ShadowPlan shadows;
    shadows.lights.resize(scene.lights.size());
    if (casters.low.x <= casters.high.x) {
        shadows = plan_shadows(scene, aspect, casters, options.shadow_resolution,
                               pixels_at_one_meter, options.probes);
    }
    shadow_atlas->place(shadows);
    if (shadow_atlas->layers() > shadow_framebuffers.size()) {
        make_shadow_maps(shadow_atlas->layers());
        shadow_atlas->forget_contents();
        replaced = true;
    }
    shadow_draws.clear();
    shown_shadow_tiles.clear();
    for (size_t i = 0; i < shadows.views.size(); ++i) {
        shown_shadow_tiles.push_back(shadow_atlas->tile(i));
    }
    for (size_t light = 0; light < scene.lights.size(); ++light) {
        const ShadowPlan::LightViews& views = shadows.lights[light];
        if (views.count == 0) continue;
        const RenderScene::LightSource& source = scene.lights[light];
        const bool directional = source.light.type == LightType::kDirectional;
        std::vector<bool> near_light(sorted.size());
        uint64_t nearby = 0;
        for (size_t i = 0; i < sorted.size(); ++i) {
            if (!sorted[i].casts_shadows) continue;
            near_light[i] = directional || glm::distance(spheres[i].center, source.position) <
                                               spheres[i].radius + source.light.range;
            if (near_light[i]) nearby = mix_hash(nearby, looks[i]);
        }
        const int end = std::max(views.first + views.count, views.probes + 1);
        for (size_t view = static_cast<size_t>(views.first); view < static_cast<size_t>(end);
             ++view) {
            if (shadow_atlas->same_nearby(view, nearby)) continue;
            const CullView seen = shadow_cull_view(shadows.views[view]);
            const size_t first_draw = arguments.size();
            const size_t first_visible = visible_instances.size();
            ShadowDraw draw{static_cast<uint32_t>(view), {}};
            for (const bool solid : {true, false}) {
                for (const Group& group : groups) {
                    if (!group.casts_shadows || (group.kind.layer == kSolid) != solid) continue;
                    add_to(draw.batches, group, solid ? 0 : 1, seen, &near_light);
                }
            }
            uint64_t contents = 0;
            for (size_t i = first_visible; i < visible_instances.size(); ++i) {
                contents = mix_hash(contents, looks[visible_instances[i]]);
            }
            if (shadow_atlas->same_contents(view, nearby, contents)) {
                arguments.resize(first_draw);
                visible_instances.resize(first_visible);
            } else {
                shadow_draws.push_back(std::move(draw));
            }
        }
    }

    // What light probes see depends on all of this, and nothing else.
    std::string shapes;
    std::string light_state;
    // Animated meshes receive bounced light, but do not affect it. They never stand still, so the
    // probes would never finish.
    // See-through surfaces hardly change the light around them.
    std::vector<SurroundingDraws::Surface> captured;
    std::vector<ProbeField::Thing> things;
    for (const Group& group : groups) {
        if (group.animated || group.kind.layer == kSeeThrough) continue;
        captured.push_back({group.draw, group.levels});
    }
    const auto probe_volumes = options.probes ? scene.probes : decltype(scene.probes)();
    if (!probe_volumes.empty()) {
        for (const SurroundingDraws::Surface& surface : captured) {
            const uint32_t first = surface.draw.startInstanceLocation;
            for (uint32_t i = first; i < first + surface.draw.instanceCount; ++i) {
                things.push_back({sorted[i].world, sorted[i].mesh, sorted[i].material, spheres[i]});
            }
        }
        append_bytes(shapes, gpu_materials);
        append_bytes(shapes, mesh_version);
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
    replaced = probes->update(commands, probe_volumes, std::move(shapes), std::move(things),
                              std::move(light_state), hurry) ||
               replaced;
    probes->plan(captured, spheres, scales, glm::vec3(scene.camera_world[3]), hurry, arguments,
                 visible_instances);
    if (water) {
        replaced = water->update(commands, scene, eye, frame_number != first_frame) || replaced;
    }
    shown_mirror = nearest_mirror(scene, eye);
    if (shown_mirror >= 0) {
        replaced = mirror->update(scene.mirrors[static_cast<size_t>(shown_mirror)]) || replaced;
        std::vector<SurroundingDraws::Surface> around;
        for (const Group& group : groups) {
            if (group.kind.layer != kSeeThrough) around.push_back({group.draw, group.levels});
        }
        std::vector<bool> shown;
        shown.reserve(sorted.size());
        // The mirror itself is all around the middle, so it would hide everything else.
        for (const RenderScene::Instance& instance : sorted) {
            shown.push_back(instance.mirror != shown_mirror);
        }
        mirror->plan(around, spheres, scales, shown, arguments, visible_instances);
    } else {
        replaced = mirror->update(std::nullopt) || replaced;
    }
    const bool focus = scene.camera.f_stop > 0.0f;
    const bool motion = scene.camera.shutter > 0.0f;
    replaced = replaced || focus != lens_focus || motion != lens_motion;
    lens_focus = focus;
    lens_motion = motion;
    remove_unused_textures();
    std::vector<GpuLight> gpu_lights;
    has_area_lights = false;
    for (size_t i = 0; i < scene.lights.size(); ++i) {
        const auto& [light, position, direction, side, in_sky] = scene.lights[i];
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
             glm::vec4(light.color * light.intensity, 0.0f),
             glm::vec4(std::cos(glm::radians(light.inner_angle)),
                       std::cos(glm::radians(light.outer_angle)), in_sky ? 1.0f : 0.0f, 0.0f),
             glm::vec4(side * light.width * 0.5f, light.height * 0.5f),
             glm::vec4(light_size, shadows.lights[i].first, shadows.lights[i].count,
                       shadows.lights[i].probes)});
    }

    draws.upload(rhi, commands, arguments);
    replaced = instances.upload(rhi, commands, gpu_instances) || replaced;
    replaced = visible.upload(rhi, commands, visible_instances) || replaced;
    if (late_draws > 0) {
        hidden_culling->begin(commands, candidates, late_draws, draws.handle, visible.handle);
        shown_meshes = hidden_culling->shown();
    }
    replaced = materials.upload(rhi, commands, gpu_materials) || replaced;
    replaced = lights.upload(rhi, commands, gpu_lights) || replaced;
    const float zoom = 1.0f / std::tan(glm::radians(scene.camera.fov) * 0.5f);
    const LightGrid grid =
        build_light_grid(scene.lights, scene.camera_world, {zoom / aspect, zoom}, {width, height});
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
        state.bindings.push_back(texture_table);
        state.indexBuffer = {indices, nvrhi::Format::R32_UINT, 0};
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
    for (const auto& [view, batches] : shadow_draws) {
        const ShadowAtlas::Tile& tile = shown_shadow_tiles[view];
        state.framebuffer = shadow_framebuffers[tile.layer];
        const nvrhi::Viewport area(
            static_cast<float>(tile.x), static_cast<float>(tile.x + tile.size),
            static_cast<float>(tile.y), static_cast<float>(tile.y + tile.size), 0.0f, 1.0f);
        state.viewport = {};
        state.viewport.addViewportAndScissorRect(area);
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
        for (const DrawBatch& batch : batches) {
            state.pipeline = shadow_pipeline(batch.kind == 0, batch.shader);
            commands->setGraphicsState(state);
            commands->setPushConstants(&view, sizeof(view));
            draw_range(batch.range);
        }
    }
}

void Renderer::Impl::draw_probes() {
    probes->render(commands, texture_table, draws.handle);
}

void Renderer::Impl::draw_meshes() {
    const nvrhi::Color zero(0.0f);
    commands->clearTextureFloat(albedo, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(normal, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(surface_normal, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(velocity, nvrhi::AllSubresources, zero);
    commands->clearTextureFloat(hdr, nvrhi::AllSubresources, zero);
    commands->clearDepthStencilTexture(depth, nvrhi::AllSubresources, true, 0.0f, false, 0);
    if (is_rich) {
        commands->clearTextureFloat(rich->finish, nvrhi::AllSubresources, zero);
        // The lighting pass covers all of it, but llvmpipe blends it with what was there before.
        commands->clearTextureFloat(rich->skin_light, nvrhi::AllSubresources, zero);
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
    state.bindings.push_back(texture_table);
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
        impl->shafts->ready() && impl->sky_painter.ready() && impl->lens.ready() &&
        impl->meter.ready() && impl->bloom.ready() &&
        (!impl->temporal || impl->temporal->ready()) &&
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
        // The bars around the picture stay like this.
        r.commands->clearTextureFloat(r.final, nvrhi::AllSubresources,
                                      nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
    }
    const auto milliseconds_since = [](std::chrono::steady_clock::time_point start) {
        const auto passed = std::chrono::steady_clock::now() - start;
        return std::chrono::duration<float, std::milli>(passed).count();
    };
    r.adapt_exposure_to(scene);
    const bool sky_changed =
        scene.air ? r.sky_maps.show_painted(r.commands) : r.sky_maps.update(r.commands, scene.sky);
    r.new_sky = r.new_sky || (scene.air && sky_changed);
    r.upload_scene(scene, sky_changed);
    const FrameConstants frame = r.frame_constants(scene);
    r.commands->writeBuffer(r.frame_buffer, &frame, sizeof(frame));
    for (int i = 0; i < kPassCount; ++i) {
        const PassIndex index = static_cast<PassIndex>(i);
        const auto start = std::chrono::steady_clock::now();
        r.rhi->resetTimerQuery(r.passes[i].timers[slot]);
        r.commands->beginMarker(kPassNames[i]);
        r.commands->beginTimerQuery(r.passes[i].timers[slot]);
        if (index == kGbuffer) {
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
            r.mirror->render(r.commands, r.texture_table, r.draws.handle);
        } else if (index == kReflections) {
            if (r.reflections) r.reflections->run(r.commands);
        } else if (index == kShafts) {
            if (r.has_shafts) r.shafts->run(r.commands);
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
            if (r.shows_glass || r.shows_water()) r.picture_copy->run(r.commands, r.hdr);
        } else if (index == kWater) {
            if (r.shows_water()) r.water->render(r.commands, r.seen_area(r.width, r.height));
            // For glass in front of the water.
            if (r.shows_water() && r.shows_glass) r.picture_copy->run(r.commands, r.hdr);
        } else if (r.options.occlusion || (index != kOcclusion && index != kOcclusionBlur)) {
            r.draw_fullscreen(index);
        }
        r.commands->endTimerQuery(r.passes[i].timers[slot]);
        r.commands->endMarker();
        r.passes[i].cpu_ms = milliseconds_since(start);
    }
    r.commands->close();
    r.rhi->executeCommandList(r.commands);
    r.rhi->setEventQuery(finished, nvrhi::CommandQueue::Graphics);
    ++r.frame_number;
    r.still_frames = r.probes->settled() ? r.still_frames + 1 : 0;
    r.rhi->runGarbageCollection();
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
    sides[1] = {impl_->gpu_ms, impl_->shown_meshes.triangles};
    if (impl_->shows_left) sides[0] = impl_->left->work()[1];
    return sides;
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
    if (target == "normal") return r.gpu.read_texture(r.normal);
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
