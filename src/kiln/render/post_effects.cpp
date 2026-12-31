#include "kiln/render/post_effects.h"

#include <algorithm>
#include <bit>

namespace kiln {
namespace {

using Input = nvrhi::BindingLayoutItem;
using Item = nvrhi::BindingSetItem;

constexpr nvrhi::Format kFormat = nvrhi::Format::RGBA16_FLOAT;
constexpr uint32_t kBloomLevels = 7;
constexpr uint32_t kCopyLevels = 7;

nvrhi::SamplerHandle make_smooth_sampler(nvrhi::IDevice* device) {
    nvrhi::SamplerDesc desc;
    desc.setAllFilters(true);
    desc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
    return device->createSampler(desc);
}

void copy(nvrhi::ICommandList* commands, nvrhi::ITexture* to, nvrhi::ITexture* from) {
    commands->copyTexture(to, nvrhi::TextureSlice(), from, nvrhi::TextureSlice());
}

}  // namespace

TemporalFilter::TemporalFilter(nvrhi::IDevice* device, uint32_t width, uint32_t height)
    : pass_(device, shaders::temporal_comp(),
            {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0), Input::Texture_SRV(1),
             Input::Texture_SRV(2), Input::Texture_SRV(3), Input::Texture_SRV(4), Input::Sampler(0),
             Input::Texture_UAV(0)}),
      sampler_(make_smooth_sampler(device)),
      history_(make_storage_texture(device, "temporal history", kFormat, width, height)),
      result_(make_storage_texture(device, "temporal result", kFormat, width, height)) {}

void TemporalFilter::bind(nvrhi::IBuffer* frame, nvrhi::ITexture* hdr, nvrhi::ITexture* depth,
                          nvrhi::ITexture* velocity, nvrhi::ITexture* cloud_distance) {
    bindings_ = pass_.bind({Item::ConstantBuffer(0, frame), Item::Texture_SRV(0, hdr),
                            Item::Texture_SRV(1, depth), Item::Texture_SRV(2, velocity),
                            Item::Texture_SRV(3, history_), Item::Texture_SRV(4, cloud_distance),
                            Item::Sampler(0, sampler_), Item::Texture_UAV(0, result_)});
}

void TemporalFilter::run(nvrhi::ICommandList* commands) {
    const nvrhi::TextureDesc& size = result_->getDesc();
    pass_.run(commands, bindings_, size.width, size.height);
    copy(commands, history_, result_);
}

// Must match small_depth.glsl.
constexpr uint32_t kDepthTile = 4;

SmallDepth::SmallDepth(nvrhi::IDevice* device, uint32_t width, uint32_t height)
    : pass_(device, shaders::small_depth_comp(),
            {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0), Input::Texture_UAV(0)}),
      result_(make_storage_texture(device, "small depth", nvrhi::Format::R32_FLOAT,
                                   (width + kDepthTile - 1) / kDepthTile,
                                   (height + kDepthTile - 1) / kDepthTile)) {}

void SmallDepth::bind(nvrhi::IBuffer* frame, nvrhi::ITexture* depth) {
    bindings_ = pass_.bind({Item::ConstantBuffer(0, frame), Item::Texture_SRV(0, depth),
                            Item::Texture_UAV(0, result_)});
}

void SmallDepth::run(nvrhi::ICommandList* commands) {
    pass_.run(commands, bindings_, result_->getDesc().width, result_->getDesc().height);
}

ScreenReflections::ScreenReflections(nvrhi::IDevice* device, uint32_t width, uint32_t height)
    : trace_(device, shaders::reflection_trace_comp(),
             {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0), Input::Texture_SRV(1),
              Input::Texture_SRV(2), Input::Texture_SRV(3), Input::Texture_SRV(4),
              Input::Sampler(0), Input::Texture_UAV(0)}),
      filter_(device, shaders::reflection_filter_comp(),
              {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0), Input::Texture_SRV(1),
               Input::Texture_SRV(2), Input::Texture_SRV(3), Input::Texture_SRV(4),
               Input::Sampler(0), Input::Texture_UAV(0)}),
      sampler_(make_smooth_sampler(device)),
      raw_(make_storage_texture(device, "raw reflections", kFormat, width, height)),
      history_(make_storage_texture(device, "reflection history", kFormat, width, height)),
      result_(make_storage_texture(device, "reflections", kFormat, width, height)) {}

void ScreenReflections::bind(const Inputs& inputs) {
    trace_bindings_ = trace_.bind(
        {Item::ConstantBuffer(0, inputs.frame), Item::Texture_SRV(0, inputs.normal),
         Item::Texture_SRV(1, inputs.depth), Item::Texture_SRV(2, inputs.velocity),
         Item::Texture_SRV(3, inputs.last_picture), Item::Texture_SRV(4, inputs.small_depth),
         Item::Sampler(0, sampler_), Item::Texture_UAV(0, raw_)});
    filter_bindings_ =
        filter_.bind({Item::ConstantBuffer(0, inputs.frame), Item::Texture_SRV(0, inputs.normal),
                      Item::Texture_SRV(1, inputs.depth), Item::Texture_SRV(2, inputs.velocity),
                      Item::Texture_SRV(3, raw_), Item::Texture_SRV(4, history_),
                      Item::Sampler(0, sampler_), Item::Texture_UAV(0, result_)});
}

void ScreenReflections::run(nvrhi::ICommandList* commands) {
    const nvrhi::TextureDesc& size = result_->getDesc();
    // Only half of the pixels follow a ray, see reflections.glsl.
    trace_.run(commands, trace_bindings_, (size.width + 1) / 2, size.height);
    filter_.run(commands, filter_bindings_, size.width, size.height);
    copy(commands, history_, result_);
}

void ScreenReflections::clear(nvrhi::ICommandList* commands) {
    commands->clearTextureFloat(result_, nvrhi::AllSubresources, nvrhi::Color(0.0f));
    commands->clearTextureFloat(history_, nvrhi::AllSubresources, nvrhi::Color(0.0f));
}

LightShafts::LightShafts(nvrhi::IDevice* device, uint32_t width, uint32_t height)
    : pass_(device, shaders::shafts_comp(),
            {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0),
             Input::StructuredBuffer_SRV(3), Input::Texture_SRV(4), Input::StructuredBuffer_SRV(5),
             Input::Texture_SRV(29), Input::Sampler(1), Input::Sampler(2), Input::Texture_UAV(0)}),
      result_(make_storage_texture(device, "light shafts", kFormat, (width + 1) / 2,
                                   (height + 1) / 2)) {}

void LightShafts::bind(const Inputs& inputs) {
    bindings_ = pass_.bind(
        {Item::ConstantBuffer(0, inputs.frame), Item::Texture_SRV(0, inputs.depth),
         Item::StructuredBuffer_SRV(3, inputs.lights), Item::Texture_SRV(4, inputs.shadow_maps),
         Item::StructuredBuffer_SRV(5, inputs.shadow_views),
         Item::Texture_SRV(29, inputs.cloud_shade), Item::Sampler(1, inputs.shadow_sampler),
         Item::Sampler(2, inputs.sky_sampler), Item::Texture_UAV(0, result_)});
}

void LightShafts::run(nvrhi::ICommandList* commands) {
    pass_.run(commands, bindings_, result_->getDesc().width, result_->getDesc().height);
}

PictureCopy::PictureCopy(nvrhi::IDevice* device, uint32_t width, uint32_t height)
    : shrink_(device, shaders::bloom_shrink_comp(),
              {Input::PushConstants(0, sizeof(uint32_t)), Input::Texture_SRV(0), Input::Sampler(0),
               Input::Texture_UAV(0)}),
      sampler_(make_smooth_sampler(device)) {
    const uint32_t levels = static_cast<uint32_t>(std::bit_width(std::max(width, height)));
    result_ = make_storage_texture(device, "picture copy", kFormat, width, height,
                                   std::min(levels, kCopyLevels));
    for (uint32_t level = 1; level < result_->getDesc().mipLevels; ++level) {
        bindings_.push_back(
            shrink_.bind({Item::PushConstants(0, sizeof(uint32_t)),
                          Item::Texture_SRV(0, result_, nvrhi::Format::UNKNOWN,
                                            nvrhi::TextureSubresourceSet(level - 1, 1, 0, 1)),
                          Item::Sampler(0, sampler_),
                          Item::Texture_UAV(0, result_, nvrhi::Format::UNKNOWN,
                                            nvrhi::TextureSubresourceSet(level, 1, 0, 1))}));
    }
}

void PictureCopy::run(nvrhi::ICommandList* commands, nvrhi::ITexture* picture, bool only_first) {
    commands->copyTexture(result_, nvrhi::TextureSlice(), picture, nvrhi::TextureSlice());
    if (only_first) return;
    const nvrhi::TextureDesc& size = result_->getDesc();
    for (size_t level = 1; level <= bindings_.size(); ++level) {
        shrink_.run(commands, bindings_[level - 1], std::max(size.width >> level, 1u),
                    std::max(size.height >> level, 1u), 1, uint32_t{0});
    }
}

Bloom::Bloom(nvrhi::IDevice* device, uint32_t width, uint32_t height)
    : shrink_(device, shaders::bloom_shrink_comp(),
              {Input::PushConstants(0, sizeof(uint32_t)), Input::Texture_SRV(0), Input::Sampler(0),
               Input::Texture_UAV(0)}),
      grow_(device, shaders::bloom_grow_comp(),
            {Input::Texture_SRV(0), Input::Sampler(0), Input::Texture_UAV(0)}),
      sampler_(make_smooth_sampler(device)) {
    const uint32_t half_width = std::max(width / 2, 1u);
    const uint32_t half_height = std::max(height / 2, 1u);
    const uint32_t possible =
        static_cast<uint32_t>(std::bit_width(std::max(half_width, half_height)));
    result_ = make_storage_texture(device, "bloom", kFormat, half_width, half_height,
                                   std::min(possible, kBloomLevels));
}

void Bloom::bind(nvrhi::ITexture* picture) {
    shrink_bindings_.clear();
    grow_bindings_.clear();
    const auto level_of = [](nvrhi::ITexture* texture, uint32_t level) {
        return Item::Texture_SRV(0, texture, nvrhi::Format::UNKNOWN,
                                 nvrhi::TextureSubresourceSet(level, 1, 0, 1));
    };
    const auto target = [&](uint32_t level) {
        return Item::Texture_UAV(0, result_, nvrhi::Format::UNKNOWN,
                                 nvrhi::TextureSubresourceSet(level, 1, 0, 1));
    };
    for (uint32_t level = 0; level < result_->getDesc().mipLevels; ++level) {
        shrink_bindings_.push_back(
            shrink_.bind({Item::PushConstants(0, sizeof(uint32_t)),
                          level == 0 ? level_of(picture, 0) : level_of(result_, level - 1),
                          Item::Sampler(0, sampler_), target(level)}));
        if (level == 0) continue;
        grow_bindings_.push_back(
            grow_.bind({level_of(result_, level), Item::Sampler(0, sampler_), target(level - 1)}));
    }
}

void Bloom::run(nvrhi::ICommandList* commands) {
    const nvrhi::TextureDesc& size = result_->getDesc();
    const auto width = [&](size_t level) { return std::max(size.width >> level, 1u); };
    const auto height = [&](size_t level) { return std::max(size.height >> level, 1u); };
    for (size_t level = 0; level < shrink_bindings_.size(); ++level) {
        const uint32_t is_first = level == 0 ? 1 : 0;
        shrink_.run(commands, shrink_bindings_[level], width(level), height(level), 1, is_first);
    }
    for (size_t level = grow_bindings_.size(); level > 0; --level) {
        grow_.run(commands, grow_bindings_[level - 1], width(level - 1), height(level - 1));
    }
}

}  // namespace kiln
