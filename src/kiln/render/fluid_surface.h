#pragma once

#include <array>
#include <vector>

#include "kiln/render/compute_pass.h"
#include "kiln/render/fluids.h"
#include "kiln/render/probes.h"

namespace kiln {

// Draws flowing water: the depth of its drops, smoothed into a surface that light falls on.
class FluidSurface {
public:
    FluidSurface(nvrhi::IDevice* device, nvrhi::ITexture* picture, nvrhi::ITexture* velocity,
                 nvrhi::ITexture* depth);

    struct Resources {
        nvrhi::IBuffer* light_sets;
        nvrhi::IBuffer* area_light_table;
        nvrhi::ITexture* mirror;
        nvrhi::ITexture* behind;  // the picture without this water
    };
    void bind(const ProbeField& probes, const ProbeField::Resources& around, const Resources& r);
    // Pixels: how many a meter covers at a distance of 1 meter.
    void render(nvrhi::ICommandList* commands, const Fluids& fluids, float pixels, float seconds,
                const nvrhi::Rect& area, bool has_area_lights);
    bool ready() const;

private:
    nvrhi::IDevice* device_;
    nvrhi::ITexture* depth_;
    nvrhi::IBuffer* frame_ = nullptr;
    nvrhi::BindingLayoutHandle drop_layout_;
    nvrhi::BindingLayoutHandle surface_layout_;
    nvrhi::GraphicsPipelineHandle drop_pipeline_;
    nvrhi::GraphicsPipelineHandle light_pipeline_;
    nvrhi::GraphicsPipelineHandle area_light_pipeline_;
    nvrhi::GraphicsPipelineHandle surface_pipeline_;
    nvrhi::FramebufferHandle drop_target_;
    nvrhi::FramebufferHandle light_target_;
    nvrhi::FramebufferHandle surface_target_;
    ComputePass smooth_;
    ComputePass slope_;
    ComputePass behind_;
    // Half as large as the picture:
    nvrhi::TextureHandle solid_depth_;
    nvrhi::TextureHandle near_;  // 1 / the distance of the nearest drop
    nvrhi::TextureHandle sums_;  // how much water and foam there is, and how it moves
    std::array<nvrhi::TextureHandle, 2> distance_;
    nvrhi::TextureHandle shape_;      // normal and distance
    nvrhi::TextureHandle reflected_;  // see fluid_light.glsl
    nvrhi::TextureHandle diffuse_;
    nvrhi::BufferHandle looks_;
    std::array<nvrhi::BindingSetHandle, 2> smooth_bindings_;
    nvrhi::BindingSetHandle behind_bindings_;
    nvrhi::BindingSetHandle slope_bindings_;
    nvrhi::BindingSetHandle light_bindings_;
    nvrhi::BindingSetHandle surface_bindings_;
    std::vector<nvrhi::BindingSetHandle> drop_bindings_;  // one for each fluid
};

}  // namespace kiln
