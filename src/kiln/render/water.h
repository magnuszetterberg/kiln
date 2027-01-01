#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "kiln/assets/waves.h"
#include "kiln/render/compute_pass.h"
#include "kiln/render/culling.h"
#include "kiln/render/probes.h"
#include "kiln/render/render_scene.h"
#include "kiln/render/ripples.h"
#include "kiln/render/shadow_tiles.h"

namespace kiln {

// Draws lakes and seas over the finished picture of everything solid. Waves are added up into
// images, which move the corners of a grid and tilt the surface between them.
class WaterPass {
public:
    WaterPass(nvrhi::IDevice* device, nvrhi::ITexture* picture, nvrhi::ITexture* velocity,
              nvrhi::ITexture* depth);

    // Decides what to draw in this frame. Returns true if the textures were replaced. Without a
    // frame before this one, nothing moved.
    bool update(nvrhi::ICommandList* commands, const RenderScene& scene, const CullView& eye,
                bool has_past);
    // How far one can see from this camera before water hides everything. Infinite above it.
    float reach(const RenderScene& scene) const;
    // For this many lights with shadows. Returns true if textures were replaced.
    bool make_room(uint32_t lights) { return shadow_tiles_.make_room(lights); }
    // Whether any water can be seen.
    bool shown() const { return part_count_ > 0 || inside_ >= 0; }

    struct Around {
        glm::vec4 color_clarity;
        glm::vec4 light_height;  // onto the surface, and how high that is
    };
    // The water that the camera is below, for everything that is drawn after it.
    std::optional<Around> around_camera() const { return around_; }

    struct Resources {
        nvrhi::IBuffer* light_sets;
        nvrhi::IBuffer* area_light_table;
        nvrhi::ITexture* mirror;
        nvrhi::ITexture* behind;  // the picture without water
        nvrhi::ITexture* albedo;  // and how metallic
        nvrhi::ITexture* occlusion;
        nvrhi::ITexture* normal;  // and how rough
        nvrhi::ITexture* clouds;
    };
    void bind(const ProbeField& probes, const ProbeField::Resources& around, const Resources& r);
    // Only draws what is in the area.
    // Flowing water makes ripples where it falls into this one. Call it after that has moved.
    void move_ripples(nvrhi::ICommandList* commands, const RenderScene& scene,
                      const Fluids& fluids) {
        ripples_.step(commands, scene, fluids);
    }
    void render(nvrhi::ICommandList* commands, const nvrhi::Rect& area);
    bool ready() const;

private:
    static constexpr float kHighestWave = 5.0f;  // times the usual height of waves
    struct Known {
        Water water;
        WaveSet waves;
        glm::vec3 position{0.0f};
        std::array<float, kWaveSizes> usual_push{};  // of each size of waves
        bool uploaded = false;
        std::vector<glm::vec4> variance;
    };
    void make_images(uint32_t waters);
    void add_parts(const Known& known, const glm::mat4& place, const glm::vec4& grid,
                   uint32_t index, const CullView& eye, std::vector<uint32_t>& parts) const;

    nvrhi::IDevice* device_;
    nvrhi::ITexture* picture_;
    nvrhi::ITexture* depth_;
    ComputePass add_rows_;
    ComputePass add_columns_;
    ComputePass find_foam_;
    ComputePass shrink_;
    ComputePass draw_lace_;
    ShadowTiles shadow_tiles_;
    Ripples ripples_;
    nvrhi::BindingLayoutHandle layout_;
    nvrhi::BindingLayoutHandle inside_layout_;
    nvrhi::GraphicsPipelineHandle depth_pipeline_;
    nvrhi::GraphicsPipelineHandle surface_pipeline_;
    std::array<nvrhi::GraphicsPipelineHandle, 2> inside_pipelines_;
    nvrhi::FramebufferHandle depth_target_;
    nvrhi::FramebufferHandle surface_target_;
    nvrhi::FramebufferHandle inside_target_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::TextureHandle solid_depth_;
    nvrhi::BufferHandle cells_;
    nvrhi::BufferHandle tiles_;
    nvrhi::BufferHandle rows_;
    nvrhi::BufferHandle waters_;
    nvrhi::BufferHandle parts_;
    nvrhi::BufferHandle indices_;

    // Images of the waves now and in the last picture, which take turns.
    std::array<nvrhi::TextureHandle, 2> offsets_;
    nvrhi::TextureHandle slopes_;
    nvrhi::TextureHandle foam_;
    nvrhi::TextureHandle lace_;  // what foam looks like, drawn once
    bool lace_drawn_ = false;
    nvrhi::BindingSetHandle row_bindings_;
    std::array<nvrhi::BindingSetHandle, 2> column_bindings_;
    nvrhi::BindingSetHandle foam_bindings_;
    std::array<std::vector<nvrhi::BindingSetHandle>, 2> shrink_bindings_;  // one for each level
    std::array<nvrhi::BindingSetHandle, 2> surface_bindings_;
    std::array<nvrhi::BindingSetHandle, 2> inside_bindings_;
    uint32_t room_ = 0;  // for this many waters in the images

    std::vector<Known> known_;
    double time_ = 0.0;
    uint32_t count_ = 0;
    uint32_t part_count_ = 0;
    int inside_ = -1;  // the water that the camera is in, or almost
    std::optional<Around> around_;
    bool far_below_ = false;  // deeper than any wave of the only water
    uint32_t turn_ = 0;
    bool has_past_ = false;
};

}  // namespace kiln
