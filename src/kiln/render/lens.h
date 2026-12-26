#pragma once

#include <cstdint>

#include "kiln/render/compute_pass.h"

namespace kiln {

// Blurs what is out of focus, and what moves while the shutter is open. Sources are listed in
// docs/rendering-research.md.
class Lens {
public:
    Lens(nvrhi::IDevice* device, uint32_t width, uint32_t height);

    struct Inputs {
        nvrhi::IBuffer* frame;
        nvrhi::ITexture* depth;
        nvrhi::ITexture* velocity;
        nvrhi::ITexture* picture;
    };
    // The result is the picture of the inputs if neither effect is on.
    void bind(const Inputs& inputs, bool focus, bool motion);
    void run(nvrhi::ICommandList* commands);
    nvrhi::ITexture* result() const { return result_; }
    bool ready() const;

private:
    void make_targets();

    nvrhi::IDevice* device_;
    uint32_t width_;
    uint32_t height_;
    nvrhi::SamplerHandle sampler_;
    ComputePass tiles_pass_;
    ComputePass shrink_pass_;
    ComputePass blur_pass_;
    ComputePass combine_pass_;
    ComputePass motion_pass_;
    // Made when they are first needed.
    nvrhi::TextureHandle raw_tiles_;
    nvrhi::TextureHandle tiles_;
    nvrhi::TextureHandle half_picture_;
    nvrhi::TextureHandle blurry_;
    nvrhi::TextureHandle focused_;
    nvrhi::TextureHandle smeared_;
    // Null for effects that are off.
    nvrhi::BindingSetHandle find_tiles_;
    nvrhi::BindingSetHandle spread_tiles_;
    nvrhi::BindingSetHandle shrink_;
    nvrhi::BindingSetHandle blur_;
    nvrhi::BindingSetHandle combine_;
    nvrhi::BindingSetHandle motion_;
    nvrhi::ITexture* result_ = nullptr;
};

}  // namespace kiln
