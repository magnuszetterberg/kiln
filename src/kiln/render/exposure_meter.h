#pragma once

#include <array>
#include <optional>
#include <span>

#include "kiln/render/compute_pass.h"
#include "kiln/scene/components.h"

namespace kiln {

// Measures how bright pictures are. The CPU knows the result when the GPU has finished the frame.
class ExposureMeter {
public:
    static constexpr size_t kFrames = 3;  // that can be under way at once
    static constexpr uint32_t kBins = 128;

    explicit ExposureMeter(nvrhi::IDevice* device);

    void bind(nvrhi::ITexture* picture);
    void measure(nvrhi::ICommandList* commands, uint64_t frame);
    // Of the frame that used the same place before. Each result is given once.
    std::optional<float> read(uint64_t frame);
    // What was measured no longer counts.
    void forget() { pending_.fill(false); }
    bool ready() const { return pass_.ready(); }

    // The average in stops, where 0 is a brightness of 1. Leaves out the darkest and the brightest
    // parts, so that a lamp or a shadow does not change the picture. Nothing if all is black.
    static std::optional<float> average(std::span<const uint32_t> counts);

private:
    nvrhi::IDevice* device_;
    ComputePass pass_;
    nvrhi::SamplerHandle sampler_;
    nvrhi::BufferHandle counts_;
    std::array<nvrhi::BufferHandle, kFrames> results_;
    std::array<bool, kFrames> pending_{};
    nvrhi::BindingSetHandle bindings_;
};

// Stops that a camera adds to a picture with this average, once it is used to it.
float adapted_exposure(const AutoExposure& settings, float average);
// The same on the way there, after some more seconds.
float adapt_exposure(const AutoExposure& settings, float now, float target, float seconds);

}  // namespace kiln
