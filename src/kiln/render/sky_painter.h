#pragma once

#include <vector>

#include "kiln/render/compute_pass.h"
#include "kiln/render/render_scene.h"
#include "kiln/render/sky_maps.h"

namespace kiln {

// Calculates the sky of an atmosphere: the colors of the air, clouds with volume, and the shade of
// those clouds on the land.
class SkyPainter {
public:
    // Of the frame constants. Must match frame.glsl.
    struct Constants {
        glm::vec4 sun{0.0f};          // toward it. w: 1 if there is an atmosphere
        glm::vec4 sunlight{0.0f};     // w: haze
        glm::vec4 moon{0.0f};         // toward it. w: how bright stars are
        glm::vec4 moonlight{0.0f};    // w: how bright the darkest night is
        glm::vec4 clouds{0.0f};       // how much of the sky, height, thickness, and density
        glm::vec4 cloud_move{0.0f};   // along X and Z. z: how far stars turned
        glm::vec4 cloud_step{0.0f};   // how far they moved. z: height of the sea
        glm::vec4 cloud_shade{0.0f};  // middle along X and Z, half of the width, and height
    };

    SkyPainter(nvrhi::IDevice* device, uint32_t width, uint32_t height);

    static Constants constants(const RenderScene& scene);
    void bind(nvrhi::IBuffer* frame, nvrhi::ITexture* depth);
    // Draws what this frame needs. Amount is for the maps that give reflections and ambient light.
    void run(nvrhi::ICommandList* commands, const Constants& constants, SkyMaps& maps,
             SkyMaps::Repaint amount);

    nvrhi::ITexture* view() const { return view_; }
    nvrhi::ITexture* through() const { return through_; }
    // Alpha is how much of the sky behind them is visible.
    nvrhi::ITexture* clouds() const { return clouds_; }
    // In kilometers. 0 where there are none.
    nvrhi::ITexture* cloud_distance() const { return cloud_distance_; }
    nvrhi::ITexture* shade() const { return shade_; }
    bool ready() const;

private:
    ComputePass find_through_;
    ComputePass find_bounce_;
    ComputePass find_view_;
    ComputePass make_lumps_;
    ComputePass draw_clouds_;
    ComputePass blend_clouds_;
    ComputePass draw_shade_;
    ComputePass paint_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::SamplerHandle lumps_sampler_;
    nvrhi::TextureHandle through_;
    nvrhi::TextureHandle bounce_;
    nvrhi::TextureHandle view_;
    nvrhi::TextureHandle lumps_;
    nvrhi::TextureHandle drawn_clouds_;  // of this frame alone
    nvrhi::TextureHandle clouds_;
    nvrhi::TextureHandle old_clouds_;
    nvrhi::TextureHandle cloud_frames_;  // how many frames are in them
    nvrhi::TextureHandle old_cloud_frames_;
    nvrhi::TextureHandle cloud_distance_;
    nvrhi::TextureHandle shade_;
    nvrhi::BindingSetHandle through_bindings_;
    nvrhi::BindingSetHandle bounce_bindings_;
    nvrhi::BindingSetHandle view_bindings_;
    nvrhi::BindingSetHandle lumps_bindings_;
    nvrhi::BindingSetHandle clouds_bindings_;
    nvrhi::BindingSetHandle blend_bindings_;
    nvrhi::BindingSetHandle shade_bindings_;
    nvrhi::IBuffer* frame_ = nullptr;
    nvrhi::ITexture* canvas_ = nullptr;  // that the bindings below are for
    nvrhi::BindingSetHandle paint_bindings_;
    bool has_lumps_ = false;
    float haze_ = -1.0f;  // of what is in through_ and bounce_
};

}  // namespace kiln
