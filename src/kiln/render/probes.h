#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <vector>

#include "kiln/render/compute_pass.h"
#include "kiln/render/culling.h"
#include "kiln/render/render_scene.h"
#include "kiln/render/surroundings.h"

namespace kiln {

// Light probes: a grid of points that remember the light around them, so that it can bounce between
// surfaces. Each probe takes small pictures of the surfaces around it, which are only taken again
// when something moves. Changes in light only need new light on the old pictures.
class ProbeField {
public:
    struct Grid {
        glm::vec3 origin{0.0f};
        float spacing = 1.0f;
        glm::uvec3 counts{0};

        uint32_t total() const { return counts.x * counts.y * counts.z; }
        bool operator==(const Grid&) const = default;
    };
    static constexpr uint32_t kMaxProbes = 4096;  // in a grid
    static constexpr size_t kMaxGrids = 4;        // must match frame.glsl
    // How wrong a simpler mesh can be in the pictures of probes, by distance.
    static constexpr float kAllowedError = 0.05f;
    // The wanted grid, or a coarser one if that has too many probes.
    static Grid make_grid(const RenderScene::ProbeVolume& volume);

    struct Choice {
        std::vector<RenderScene::ProbeVolume> volumes;  // at most kMaxGrids, in the same order
        size_t left_out = 0;  // how many more are large enough in the picture
    };
    // Those that the eye is in or closest to. Those in use stay until others are clearly closer.
    // The picture is this high at a distance of one meter.
    static Choice choose(const std::vector<RenderScene::ProbeVolume>& volumes, glm::vec3 eye,
                         float picture_height, const std::vector<RenderScene::ProbeVolume>& used);

    // Everything that the probes read but do not own.
    struct Resources {
        nvrhi::IBuffer* frame;
        nvrhi::IBuffer* vertices;
        nvrhi::IBuffer* heights;
        nvrhi::IBuffer* indices;
        nvrhi::IBuffer* instances;
        nvrhi::IBuffer* copies;
        nvrhi::IBuffer* copied_meshes;
        nvrhi::IBuffer* materials;
        nvrhi::IBuffer* visible;
        nvrhi::IBuffer* lights;
        nvrhi::IBuffer* shadow_views;
        nvrhi::ITexture* shadow_maps;
        nvrhi::ITexture* sky_background;
        nvrhi::ITexture* sky_reflection;
        nvrhi::ITexture* sky_diffuse;
        nvrhi::ITexture* cloud_shade;
        nvrhi::ISampler* material_sampler;
        nvrhi::ISampler* shadow_sampler;
        nvrhi::ISampler* sky_sampler;
    };

    ProbeField(nvrhi::IDevice* device, nvrhi::IBindingLayout* material_images);

    // Something that probes can see.
    struct Thing {
        glm::mat4 world{1.0f};
        uint32_t mesh = 0;
        uint32_t look = 0;  // differs when anything about its material does
        Sphere sphere;
        bool operator==(const Thing& other) const {
            return world == other.world && mesh == other.mesh && look == other.look;
        }
    };
    // Follows changes in the scene. The string is any description of the light that differs when
    // the light does. Returns true if the textures were replaced. At most kMaxGrids volumes.
    // Copies of meshes stand still, so they are only looked at if they are another list. Not null.
    using Things = std::vector<Thing>;
    bool update(nvrhi::ICommandList* commands, const std::vector<RenderScene::ProbeVolume>& volumes,
                Things things, std::shared_ptr<const Things> copies, std::string light, bool hurry);
    using Draw = SurroundingDraws::Draw;
    using Surface = SurroundingDraws::Surface;
    // Chooses the work of this frame. Surfaces are what probes can see, and shown can leave out
    // some of their instances. Adds draws, and pairs of numbers to the list of visible instances.
    // Probes near the eye come first. In a hurry, a frame may take long, but fewer are needed.
    void plan(const std::vector<Surface>& surfaces, const InstanceList& instances,
              const std::vector<bool>& shown, glm::vec3 eye, bool hurry, std::vector<Draw>& draws,
              std::vector<uint32_t>& visible);
    // Whether a probe can see something. It cannot if that is too small and far away. The sphere
    // can also be around a group, and then largest is the radius of a single one.
    static bool sees(const std::vector<Bounds>& reach, const Sphere& sphere, float largest);
    // Whether land in a box is so close to a volume that its probes would see that it is wrong by
    // this much, in meters.
    static bool needs_blocks(const std::vector<RenderScene::ProbeVolume>& volumes,
                             const Bounds& land, float error);
    // Where the probes of each volume can be.
    static std::vector<Bounds> reach_of(const std::vector<RenderScene::ProbeVolume>& volumes);
    static Bounds reach_of(const Grid& grid);
    void bind(const Resources& resources);
    // Does what was planned. The buffer has the draws that plan() has added to.
    void render(nvrhi::ICommandList* commands, nvrhi::IDescriptorTable* material_images,
                nvrhi::IBuffer* draws);

    // From the finest to the coarsest. Their probes are numbered one after the other.
    const std::vector<Grid>& grids() const { return grids_; }
    // Which volume each of them is for.
    const std::vector<size_t>& volumes() const { return volumes_; }
    // Whether more frames would not change anything, as long as the scene stays the same.
    bool settled() const {
        return stale_count_ == 0 && again_.empty() && moves_.empty() && updates_left_ == 0;
    }
    bool ready() const;

    nvrhi::ITexture* irradiance() const { return irradiance_; }
    nvrhi::ITexture* distance() const { return distance_; }
    nvrhi::ITexture* reflection() const { return reflection_; }
    nvrhi::ITexture* places() const { return places_; }

private:
    void make_textures(nvrhi::ICommandList* commands);
    // Before has the number that each grid had until now, if it is not a new one. Those keep what
    // their probes know.
    void replace_grids(nvrhi::ICommandList* commands, std::vector<Grid> grids,
                       const std::vector<std::optional<size_t>>& before);
    void blend(nvrhi::ICommandList* commands, uint32_t kind, uint32_t first, uint32_t count,
               float keep);
    size_t grid_of(uint32_t probe) const;
    glm::vec3 position(uint32_t probe) const;
    // How much earlier than others a probe gets its first pictures.
    float head_start(uint32_t probe, glm::vec3 eye) const;

    nvrhi::IDevice* device_;
    std::vector<Grid> grids_;
    std::vector<size_t> volumes_;
    std::vector<uint64_t> ids_;  // of their volumes
    uint32_t total_ = 0;
    Things things_;
    std::shared_ptr<const Things> copies_ = std::make_shared<Things>();
    std::string light_;

    // What the probes see.
    nvrhi::TextureHandle seen_color_;
    nvrhi::TextureHandle seen_normal_;
    nvrhi::TextureHandle seen_emissive_;
    nvrhi::TextureHandle seen_distance_;
    nvrhi::TextureHandle seen_depth_;
    nvrhi::FramebufferHandle framebuffer_;
    nvrhi::TextureHandle radiance_;
    // What surfaces read.
    nvrhi::TextureHandle irradiance_;
    nvrhi::TextureHandle distance_;
    nvrhi::TextureHandle reflection_;
    // How far each probe was moved, and whether it can be used.
    nvrhi::TextureHandle places_;
    nvrhi::BufferHandle new_places_;
    nvrhi::BufferHandle list_;  // what to work on in this frame

    nvrhi::BindingLayoutHandle capture_layout_;
    nvrhi::GraphicsPipelineHandle clear_pipeline_;
    nvrhi::GraphicsPipelineHandle capture_pipeline_;
    nvrhi::BindingSetHandle capture_bindings_;
    ComputePass move_;
    nvrhi::BindingSetHandle move_bindings_;
    ComputePass relight_;
    nvrhi::BindingSetHandle relight_bindings_;
    ComputePass blend_;
    nvrhi::BindingSetHandle blend_bindings_[3];
    nvrhi::IBuffer* indices_ = nullptr;

    // New places on their way from the GPU.
    struct Move {
        nvrhi::BufferHandle buffer;
        std::vector<uint32_t> probes;
        uint64_t frame = 0;
    };
    void read_moves();
    void read_change();
    // Leaves only what the probes of a grid can see, from where the grid is after it moved.
    static Things near(const Things& all, const Bounds& around, glm::vec3 move);
    // Moves are how far each grid has moved. What moved along with a grid has not changed for it.
    // New grids have none, because their probes know nothing that could be out of date.
    using Moves = std::vector<std::optional<glm::vec3>>;
    void find_changes(const Things& old, const Things& things, const Moves& moves);
    void mark_all_stale();
    void mark_stale(uint32_t probe);
    // How soon a probe needs work that it got last in this frame.
    float urgency(uint64_t last, uint32_t probe, glm::vec3 eye) const;
    void choose_lights(glm::vec3 eye);
    // Lets probes without pictures use the light of the nearest one that has some.
    void lend_light(std::vector<glm::vec4>& places) const;
    void capture(nvrhi::ICommandList* commands, nvrhi::IDescriptorTable* material_images,
                 nvrhi::IBuffer* draws);

    // About each probe.
    struct State {
        glm::vec4 place{0.0f};      // where it takes its next pictures
        glm::vec4 old_place{0.0f};  // where it took the ones before, if it is about to move
        uint64_t captured = 0;      // the frame of its pictures, or 0
        uint64_t lit = 0;           // the frame of its light, or 0
        float drift = 0.0f;         // how far things moved in its view since its pictures
        uint8_t tries = 0;          // how often it has moved
        bool waiting = false;       // whether it has a new place, but no pictures from there
        bool stale = false;         // whether its pictures are out of date
        bool fresh = false;         // whether its light is from another place, or missing
        bool checked = false;       // whether its place is known to be a good one
    };
    std::vector<State> states_;
    uint32_t stale_count_ = 0;
    uint32_t missing_count_ = 0;   // probes without pictures
    bool missed_changes_ = false;  // whether some were too small for new pictures
    bool places_changed_ = false;
    std::vector<uint32_t> again_;  // probes that need pictures from their new place
    std::deque<Move> moves_;
    // Those that are not in use. New ones would take longer than all else that probes do.
    std::vector<nvrhi::BufferHandle> move_buffers_;
    uint64_t frame_ = 0;
    std::vector<uint32_t> planned_;  // captures in this frame
    std::vector<uint32_t> to_light_;
    bool hurry_ = false;
    uint32_t first_draw_ = 0;
    uint32_t draw_count_ = 0;
    uint32_t next_update_ = 0;   // probe
    uint32_t updates_left_ = 0;  // probes whose light is out of date, counting every bounce

    // How much light still changes, on its way from the GPU.
    struct Change {
        nvrhi::BufferHandle buffer;
        uint64_t frame = 0;
        uint32_t probes = 0;  // how many got light in their turn, or 0 if it does not count
    };
    std::array<Change, 4> changes_;
    nvrhi::BufferHandle change_;
    uint64_t updates_began_ = 0;  // frame
    uint32_t turns_ = 0;          // probes that got light in their turn in this frame
    uint32_t calm_ = 0;           // how many in a row hardly changed
};

}  // namespace kiln
