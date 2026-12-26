#pragma once

#include <memory>
#include <vector>

#include "kiln/assets/sky.h"
#include "kiln/render/compute_pass.h"

namespace kiln {

// Cube maps made from a panorama: the sky itself, and how surfaces see it.
class SkyMaps {
public:
    explicit SkyMaps(nvrhi::IDevice* device);

    // Makes the maps if the sky has changed and is not among the last few. Null stands for a white
    // sky. Returns true if the textures were replaced.
    bool update(nvrhi::ICommandList* commands, const std::shared_ptr<const Sky>& sky);

    nvrhi::ITexture* background() const { return maps_.background; }
    // Smaller versions are for rougher surfaces, from 0 for the largest to 1 for the smallest.
    nvrhi::ITexture* reflection() const { return maps_.reflection; }
    float reflection_levels() const;
    // The average of the light on a surface that faces each direction.
    nvrhi::ITexture* diffuse() const { return maps_.diffuse; }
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
    struct Maps {
        std::shared_ptr<const Sky> sky;
        nvrhi::TextureHandle background;
        nvrhi::TextureHandle reflection;
        nvrhi::TextureHandle diffuse;
    };
    Maps maps_;
    // The ones used before, latest first, so that a game can cut between places without a pause.
    std::vector<Maps> earlier_;
};

}  // namespace kiln
