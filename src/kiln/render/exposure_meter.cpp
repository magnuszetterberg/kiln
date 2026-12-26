#include "kiln/render/exposure_meter.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>

namespace kiln {
namespace {

// Must match exposure.comp.
constexpr uint32_t kPlacesAcross = 256;
constexpr uint32_t kPlacesDown = 144;
constexpr float kDarkest = -16.0f;
constexpr float kBinsPerStop = 5.0f;

}  // namespace

ExposureMeter::ExposureMeter(nvrhi::IDevice* device)
    : device_(device),
      pass_(device, shaders::exposure_comp(),
            {nvrhi::BindingLayoutItem::Texture_SRV(0), nvrhi::BindingLayoutItem::Sampler(0),
             nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0)}) {
    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
    sampler_ = device->createSampler(sampler);

    nvrhi::BufferDesc desc;
    desc.byteSize = kBins * sizeof(uint32_t);
    desc.structStride = sizeof(uint32_t);
    desc.canHaveUAVs = true;
    desc.debugName = "brightness counts";
    desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
    desc.keepInitialState = true;
    counts_ = create_buffer(device, desc);
    desc.canHaveUAVs = false;
    desc.cpuAccess = nvrhi::CpuAccessMode::Read;
    desc.debugName = "brightness counts for the CPU";
    desc.initialState = nvrhi::ResourceStates::CopyDest;
    for (nvrhi::BufferHandle& result : results_) result = create_buffer(device, desc);
}

void ExposureMeter::bind(nvrhi::ITexture* picture) {
    using Item = nvrhi::BindingSetItem;
    bindings_ = pass_.bind({Item::Texture_SRV(0, picture), Item::Sampler(0, sampler_),
                            Item::StructuredBuffer_UAV(0, counts_)});
}

void ExposureMeter::measure(nvrhi::ICommandList* commands, uint64_t frame) {
    commands->clearBufferUInt(counts_, 0);
    pass_.run(commands, bindings_, kPlacesAcross, kPlacesDown);
    commands->copyBuffer(results_[frame % kFrames], 0, counts_, 0, kBins * sizeof(uint32_t));
    pending_[frame % kFrames] = true;
}

std::optional<float> ExposureMeter::read(uint64_t frame) {
    if (!std::exchange(pending_[frame % kFrames], false)) return std::nullopt;
    nvrhi::IBuffer* const result = results_[frame % kFrames];
    const void* mapped = device_->mapBuffer(result, nvrhi::CpuAccessMode::Read);
    if (mapped == nullptr) return std::nullopt;
    std::array<uint32_t, kBins> counts{};
    std::memcpy(counts.data(), mapped, sizeof(counts));
    device_->unmapBuffer(result);
    return average(counts);
}

std::optional<float> ExposureMeter::average(std::span<const uint32_t> counts) {
    // Black is not a brightness that one can get used to.
    const double total = std::accumulate(counts.begin() + 1, counts.end(), 0.0);
    if (total <= 0.0) return std::nullopt;
    constexpr double kLeftOutDark = 0.3;
    constexpr double kLeftOutBright = 0.1;
    double from = kLeftOutDark * total;
    double left = (1.0 - kLeftOutDark - kLeftOutBright) * total;
    const double whole = left;
    double sum = 0.0;
    for (size_t bin = 1; bin < counts.size() && left > 0.0; ++bin) {
        double count = counts[bin];
        const double skipped = std::min(count, from);
        from -= skipped;
        count = std::min(count - skipped, left);
        left -= count;
        sum += count * ((static_cast<double>(bin) + 0.5) / kBinsPerStop + kDarkest);
    }
    return static_cast<float>(sum / whole);
}

float adapted_exposure(const AutoExposure& settings, float average) {
    const float kMiddleGray = std::log2(0.18f);
    const float wanted = settings.strength * (kMiddleGray - average);
    // A minimum above the maximum is a mistake, but must not crash.
    return std::max(std::min(wanted, settings.max), settings.min);
}

float adapt_exposure(const AutoExposure& settings, float now, float target, float seconds) {
    const float needed = target > now ? settings.to_dark : settings.to_bright;
    if (needed <= 0.0f) return target;
    // Nearly there after the seconds from the settings.
    return now + (target - now) * (1.0f - std::exp(-3.0f * seconds / needed));
}

}  // namespace kiln
