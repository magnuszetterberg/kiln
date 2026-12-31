#pragma once

#include <cstdint>
#include <vector>

#include "kiln/render/compute_pass.h"

namespace kiln {

// Smooths edges and noise by adding up frames whose pixels look at slightly different places. The
// result can have more pixels than the frames.
class TemporalFilter {
public:
    TemporalFilter(nvrhi::IDevice* device, uint32_t width, uint32_t height);

    void bind(nvrhi::IBuffer* frame, nvrhi::ITexture* hdr, nvrhi::ITexture* depth,
              nvrhi::ITexture* velocity, nvrhi::ITexture* cloud_distance);
    void run(nvrhi::ICommandList* commands);
    // The finished picture. Until run is called, this is that of the frame before.
    nvrhi::ITexture* result() const { return result_; }
    bool ready() const { return pass_.ready(); }

private:
    ComputePass pass_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::BindingSetHandle bindings_;
    nvrhi::TextureHandle history_;
    nvrhi::TextureHandle result_;
};

// A small copy of the depth buffer, with one pixel of each tile. Searches jump all over the screen,
// and the whole depth buffer does not fit into the caches of a GPU.
class SmallDepth {
public:
    SmallDepth(nvrhi::IDevice* device, uint32_t width, uint32_t height);

    void bind(nvrhi::IBuffer* frame, nvrhi::ITexture* depth);
    void run(nvrhi::ICommandList* commands);
    nvrhi::ITexture* result() const { return result_; }
    bool ready() const { return pass_.ready(); }

private:
    ComputePass pass_;
    nvrhi::BindingSetHandle bindings_;
    nvrhi::TextureHandle result_;
};

// Reflections of what is on the screen, found by following rays through the depth buffer.
class ScreenReflections {
public:
    ScreenReflections(nvrhi::IDevice* device, uint32_t width, uint32_t height);

    struct Inputs {
        nvrhi::IBuffer* frame;
        nvrhi::ITexture* normal;
        nvrhi::ITexture* depth;
        nvrhi::ITexture* small_depth;
        nvrhi::ITexture* velocity;
        nvrhi::ITexture* last_picture;
    };
    void bind(const Inputs& inputs);
    void run(nvrhi::ICommandList* commands);
    // Instead of run, while they are turned off.
    void clear(nvrhi::ICommandList* commands);
    // Light, multiplied by alpha, which says how much of the reflection was found.
    nvrhi::ITexture* result() const { return result_; }
    bool ready() const { return trace_.ready() && filter_.ready(); }

private:
    ComputePass trace_;
    ComputePass filter_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::BindingSetHandle trace_bindings_;
    nvrhi::BindingSetHandle filter_bindings_;
    nvrhi::TextureHandle raw_;
    nvrhi::TextureHandle history_;
    nvrhi::TextureHandle result_;
};

// Beams of light in fog, and the shadows in them.
class LightShafts {
public:
    LightShafts(nvrhi::IDevice* device, uint32_t width, uint32_t height);

    struct Inputs {
        nvrhi::IBuffer* frame;
        nvrhi::ITexture* depth;
        nvrhi::IBuffer* lights;
        nvrhi::ITexture* shadow_maps;
        nvrhi::IBuffer* shadow_views;
        nvrhi::ISampler* shadow_sampler;
        nvrhi::ITexture* cloud_shade;
        nvrhi::ISampler* sky_sampler;
    };
    void bind(const Inputs& inputs);
    void run(nvrhi::ICommandList* commands);
    // At half of the size. Alpha is the distance that it belongs to.
    nvrhi::ITexture* result() const { return result_; }
    bool ready() const { return pass_.ready(); }

private:
    ComputePass pass_;
    nvrhi::BindingSetHandle bindings_;
    nvrhi::TextureHandle result_;
};

// A copy of the picture without see-through things, for what bends or blurs it. Every level is half
// the size of the one before.
class PictureCopy {
public:
    PictureCopy(nvrhi::IDevice* device, uint32_t width, uint32_t height);

    // Without the smaller levels, it only bends.
    void run(nvrhi::ICommandList* commands, nvrhi::ITexture* picture, bool only_first = false);
    nvrhi::ITexture* result() const { return result_; }
    bool ready() const { return shrink_.ready(); }

private:
    ComputePass shrink_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::TextureHandle result_;
    std::vector<nvrhi::BindingSetHandle> bindings_;
};

// The glow around bright things that lenses and eyes add.
class Bloom {
public:
    Bloom(nvrhi::IDevice* device, uint32_t width, uint32_t height);

    void bind(nvrhi::ITexture* picture);
    void run(nvrhi::ICommandList* commands);
    nvrhi::ITexture* result() const { return result_; }
    nvrhi::ISampler* sampler() const { return sampler_; }
    bool ready() const { return shrink_.ready() && grow_.ready(); }

private:
    ComputePass shrink_;
    ComputePass grow_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::TextureHandle result_;  // half size, and every level half of the one before
    std::vector<nvrhi::BindingSetHandle> shrink_bindings_;
    std::vector<nvrhi::BindingSetHandle> grow_bindings_;
};

}  // namespace kiln
