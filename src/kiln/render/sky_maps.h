#pragma once

#include <memory>

#include "kiln/assets/sky.h"
#include "kiln/render/compute_pass.h"

namespace kiln {

// Cube maps made from a panorama: the sky itself, and how surfaces see it.
class SkyMaps {
public:
    explicit SkyMaps(nvrhi::IDevice* device);

    // Makes the maps if the sky has changed. Null stands for a white sky. Returns true if the
    // textures were replaced.
    bool update(nvrhi::ICommandList* commands, const std::shared_ptr<const Sky>& sky);

    nvrhi::ITexture* background() const { return background_; }
    // Smaller versions are for rougher surfaces, from 0 for the largest to 1 for the smallest.
    nvrhi::ITexture* reflection() const { return reflection_; }
    float reflection_levels() const;
    // The average of the light on a surface that faces each direction.
    nvrhi::ITexture* diffuse() const { return diffuse_; }
    nvrhi::ISampler* sampler() const { return sampler_; }
    bool ready() const { return project_.ready() && filter_.ready(); }

private:
    struct FilterSettings;
    void run(nvrhi::ICommandList* commands, const ComputePass& pass, nvrhi::ITexture* source,
             nvrhi::TextureSubresourceSet source_levels, nvrhi::ITexture* result, uint32_t level,
             const FilterSettings* settings);

    nvrhi::IDevice* device_;
    ComputePass project_;
    ComputePass filter_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::SamplerHandle panorama_sampler_;
    nvrhi::TextureHandle background_;
    nvrhi::TextureHandle reflection_;
    nvrhi::TextureHandle diffuse_;
    std::shared_ptr<const Sky> sky_;
};

}  // namespace kiln
