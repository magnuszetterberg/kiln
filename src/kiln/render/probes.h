#pragma once

#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <vector>

#include "kiln/render/gpu_device.h"
#include "kiln/render/render_scene.h"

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
    static constexpr uint32_t kMaxProbes = 4096;
    // The wanted grid, or a coarser one if that has too many probes.
    static Grid make_grid(const RenderScene::ProbeVolume& volume);

    // Everything that the probes read but do not own.
    struct Resources {
        nvrhi::IBuffer* frame;
        nvrhi::IBuffer* vertices;
        nvrhi::IBuffer* indices;
        nvrhi::IBuffer* instances;
        nvrhi::IBuffer* materials;
        nvrhi::IBuffer* lights;
        nvrhi::IBuffer* shadow_views;
        nvrhi::ITexture* shadow_maps;
        nvrhi::ITexture* sky_background;
        nvrhi::ITexture* sky_reflection;
        nvrhi::ITexture* sky_diffuse;
        nvrhi::ISampler* material_sampler;
        nvrhi::ISampler* shadow_sampler;
        nvrhi::ISampler* sky_sampler;
    };

    ProbeField(nvrhi::IDevice* device, nvrhi::IBindingLayout* material_images);

    // Follows changes in the scene. The strings are any description of the shapes and the light
    // that differs when they do. Returns true if the textures were replaced.
    bool update(nvrhi::ICommandList* commands,
                const std::optional<RenderScene::ProbeVolume>& volume, std::string shapes,
                std::string light);
    // How often each instance must be drawn this frame, given the number of vertices in one view.
    uint32_t plan_copies(uint64_t vertices);
    void bind(const Resources& resources);
    // The draws are for plan_copies copies of every instance.
    void render(nvrhi::ICommandList* commands, nvrhi::IDescriptorTable* material_images,
                nvrhi::IBuffer* draws, uint32_t first_draw, uint32_t draw_count);

    const Grid& grid() const { return grid_; }
    // Whether more frames would not change anything, as long as the scene stays the same.
    bool settled() const { return captures_left_ == 0 && updates_left_ == 0; }
    bool ready() const;

    nvrhi::ITexture* irradiance() const { return irradiance_; }
    nvrhi::ITexture* distance() const { return distance_; }
    nvrhi::ITexture* reflection() const { return reflection_; }

private:
    void make_textures(nvrhi::ICommandList* commands);
    void blend(nvrhi::ICommandList* commands, uint32_t kind, uint32_t first, uint32_t count);

    nvrhi::IDevice* device_;
    Grid grid_;
    std::string shapes_;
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

    nvrhi::BindingLayoutHandle capture_layout_;
    nvrhi::GraphicsPipelineHandle clear_pipeline_;
    nvrhi::GraphicsPipelineHandle capture_pipeline_;
    nvrhi::BindingSetHandle capture_bindings_;
    nvrhi::BindingLayoutHandle relight_layout_;
    nvrhi::ComputePipelineHandle relight_pipeline_;
    nvrhi::BindingSetHandle relight_bindings_;
    nvrhi::BindingLayoutHandle blend_layout_;
    nvrhi::ComputePipelineHandle blend_pipeline_;
    nvrhi::BindingSetHandle blend_bindings_[3];
    nvrhi::IBuffer* indices_ = nullptr;

    uint32_t captured_ = 0;       // probes that have pictures
    uint32_t next_capture_ = 0;   // probe
    uint32_t captures_left_ = 0;  // probes whose pictures are out of date
    uint32_t planned_ = 0;        // captures in this frame
    uint32_t next_update_ = 0;    // probe
    uint32_t updates_left_ = 0;   // probes whose light is out of date, counting every bounce
};

}  // namespace kiln
