#pragma once

#include <functional>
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

    // Shows the maps that repaint draws instead. Returns true if they were not shown before.
    bool show_painted(nvrhi::ICommandList* commands);
    // Draws a part of new maps. When all is done, what is shown turns into them bit by bit while
    // the next ones are drawn, or at once for kAll. Paint draws a face of the sky.
    using Paint = std::function<void(nvrhi::ITexture* canvas, uint32_t face)>;
    enum class Repaint { kNothing, kPart, kAll };
    void repaint(nvrhi::ICommandList* commands, const Paint& paint, Repaint amount);

    nvrhi::ITexture* background() const { return shown().background; }
    // Smaller versions are for rougher surfaces, from 0 for the largest to 1 for the smallest.
    nvrhi::ITexture* reflection() const { return shown().reflection; }
    float reflection_levels() const;
    // The average of the light on a surface that faces each direction.
    nvrhi::ITexture* diffuse() const { return shown().diffuse; }
    nvrhi::ISampler* sampler() const { return sampler_; }
    bool ready() const { return project_.ready() && filter_.ready() && blend_.ready(); }

private:
    struct FilterSettings;
    struct Maps {
        std::shared_ptr<const Sky> sky;
        nvrhi::TextureHandle background;
        nvrhi::TextureHandle reflection;
        nvrhi::TextureHandle diffuse;
    };
    void run(nvrhi::ICommandList* commands, const ComputePass& pass, nvrhi::ITexture* source,
             nvrhi::TextureSubresourceSet source_levels, nvrhi::ITexture* result, uint32_t level,
             const FilterSettings* settings);
    const Maps& shown() const { return shows_painted_ ? painted_ : maps_; }
    Maps make_maps(uint32_t size) const;
    // Make the smaller versions of the background, one level of the reflections, and diffuse light.
    void shrink(nvrhi::ICommandList* commands, const Maps& maps);
    void reflect(nvrhi::ICommandList* commands, const Maps& maps, uint32_t level);
    void spread(nvrhi::ICommandList* commands, const Maps& maps);
    // Brings what is shown closer to the next maps. A share of 1 makes them the same.
    void approach(nvrhi::ICommandList* commands, float share);

    nvrhi::IDevice* device_;
    ComputePass project_;
    ComputePass filter_;
    ComputePass blend_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::SamplerHandle panorama_sampler_;
    Maps maps_;
    Maps painted_;
    Maps next_;                   // which the ones above turn into
    Maps canvas_;                 // where the ones after that are drawn
    uint32_t painted_steps_ = 0;  // of the canvas
    bool shows_painted_ = false;
    // The ones used before, latest first, so that a game can cut between places without a pause.
    std::vector<Maps> earlier_;
};

}  // namespace kiln
