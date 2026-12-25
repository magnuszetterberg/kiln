#include "kiln/render/sky_maps.h"

#include <algorithm>
#include <bit>
#include <glm/gtc/packing.hpp>
#include <vector>

#include "kiln/render/shaders.h"

namespace kiln {
namespace {

constexpr uint32_t kMaxBackgroundSize = 1024;
constexpr uint32_t kMaxReflectionSize = 256;
constexpr uint32_t kMinReflectionSize = 8;
constexpr uint32_t kDiffuseSize = 32;
constexpr uint32_t kGroupSize = 8;

// Must match sky_filter.comp.
enum class Kind : uint32_t { kCopy, kReflection, kDiffuse };
struct FilterSettings {
    Kind kind;
    float roughness = 0.0f;
    float source_size = 1.0f;
    float level = 0.0f;
};

nvrhi::TextureHandle make_cube(nvrhi::IDevice* device, const char* name, uint32_t size,
                               uint32_t levels) {
    nvrhi::TextureDesc desc;
    desc.dimension = nvrhi::TextureDimension::TextureCube;
    desc.width = size;
    desc.height = size;
    desc.arraySize = 6;
    desc.mipLevels = levels;
    desc.format = nvrhi::Format::RGBA16_FLOAT;
    desc.isUAV = true;
    desc.debugName = name;
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return device->createTexture(desc);
}

}  // namespace

SkyMaps::SkyMaps(nvrhi::IDevice* device) : device_(device) {
    using Item = nvrhi::BindingLayoutItem;
    const auto make_step = [&](const ShaderCode& code, const std::vector<Item>& items) {
        Step step;
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = items;
        step.layout = device->createBindingLayout(layout);
        nvrhi::ShaderDesc shader;
        shader.shaderType = nvrhi::ShaderType::Compute;
        shader.debugName = code.name;
        nvrhi::ComputePipelineDesc pipeline;
        pipeline.CS = device->createShader(shader, code.words, code.size);
        pipeline.bindingLayouts = {step.layout};
        step.pipeline = device->createComputePipeline(pipeline);
        return step;
    };
    project_ = make_step(shaders::sky_project_comp(),
                         {Item::Texture_SRV(0), Item::Sampler(0), Item::Texture_UAV(0)});
    filter_ = make_step(shaders::sky_filter_comp(),
                        {Item::PushConstants(0, sizeof(FilterSettings)), Item::Texture_SRV(0),
                         Item::Sampler(0), Item::Texture_UAV(0)});

    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
    sampler_ = device->createSampler(sampler);
    sampler.addressU = nvrhi::SamplerAddressMode::Wrap;
    panorama_sampler_ = device->createSampler(sampler);
}

float SkyMaps::reflection_levels() const {
    return static_cast<float>(reflection_->getDesc().mipLevels);
}

void SkyMaps::run(nvrhi::ICommandList* commands, const Step& step, nvrhi::ITexture* source,
                  nvrhi::TextureSubresourceSet source_levels, nvrhi::ITexture* result,
                  uint32_t level, const void* settings, uint32_t settings_size) {
    using Item = nvrhi::BindingSetItem;
    nvrhi::BindingSetDesc bindings;
    if (settings_size > 0) bindings.addItem(Item::PushConstants(0, settings_size));
    bindings.addItem(Item::Texture_SRV(0, source, nvrhi::Format::UNKNOWN, source_levels));
    bindings.addItem(Item::Sampler(0, settings_size > 0 ? sampler_ : panorama_sampler_));
    bindings.addItem(Item::Texture_UAV(0, result, nvrhi::Format::UNKNOWN,
                                       nvrhi::TextureSubresourceSet(level, 1, 0, 6),
                                       nvrhi::TextureDimension::Texture2DArray));
    const nvrhi::BindingSetHandle set = device_->createBindingSet(bindings, step.layout);
    nvrhi::ComputeState state;
    state.pipeline = step.pipeline;
    state.bindings = {set};
    commands->setComputeState(state);
    if (settings_size > 0) commands->setPushConstants(settings, settings_size);
    const uint32_t size = std::max(result->getDesc().width >> level, 1u);
    const uint32_t groups = (size + kGroupSize - 1) / kGroupSize;
    commands->dispatch(groups, groups, 6);
}

bool SkyMaps::update(nvrhi::ICommandList* commands, const std::shared_ptr<const Sky>& sky) {
    if (background_ && sky == sky_) return false;
    sky_ = sky;
    if (sky == nullptr) {
        background_ = make_cube(device_, "white sky", 1, 1);
        commands->clearTextureFloat(background_, nvrhi::AllSubresources, nvrhi::Color(1.0f));
        reflection_ = background_;
        diffuse_ = background_;
        return true;
    }

    nvrhi::TextureDesc desc;
    desc.width = sky->width;
    desc.height = sky->height;
    desc.format = nvrhi::Format::RGBA16_FLOAT;
    desc.debugName = "panorama";
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    const nvrhi::TextureHandle panorama = device_->createTexture(desc);
    std::vector<uint64_t> pixels;
    pixels.reserve(sky->pixels.size());
    for (const glm::vec3& pixel : sky->pixels) {
        pixels.push_back(glm::packHalf4x16(glm::vec4(pixel, 1.0f)));
    }
    commands->writeTexture(panorama, 0, 0, pixels.data(), size_t{sky->width} * sizeof(uint64_t));

    const uint32_t size =
        std::clamp(std::bit_ceil(sky->width / 4), kMinReflectionSize, kMaxBackgroundSize);
    const uint32_t levels = static_cast<uint32_t>(std::bit_width(size));
    background_ = make_cube(device_, "sky", size, levels);
    run(commands, project_, panorama, nvrhi::AllSubresources, background_, 0, nullptr, 0);
    for (uint32_t level = 1; level < levels; ++level) {
        const FilterSettings copy{Kind::kCopy};
        run(commands, filter_, background_, nvrhi::TextureSubresourceSet(level - 1, 1, 0, 6),
            background_, level, &copy, sizeof(copy));
    }

    const uint32_t reflection_size = std::min(size, kMaxReflectionSize);
    const uint32_t reflection_count =
        static_cast<uint32_t>(std::bit_width(reflection_size / kMinReflectionSize));
    reflection_ = make_cube(device_, "sky reflection", reflection_size, reflection_count);
    for (uint32_t level = 0; level < reflection_count; ++level) {
        FilterSettings settings{Kind::kReflection};
        settings.source_size = static_cast<float>(size);
        if (level == 0) {
            settings.kind = Kind::kCopy;
            settings.level = static_cast<float>(std::bit_width(size / reflection_size) - 1);
        } else {
            settings.roughness =
                static_cast<float>(level) / static_cast<float>(reflection_count - 1);
        }
        run(commands, filter_, background_, nvrhi::AllSubresources, reflection_, level, &settings,
            sizeof(settings));
    }
    diffuse_ = make_cube(device_, "sky diffuse", kDiffuseSize, 1);
    FilterSettings settings{Kind::kDiffuse};
    settings.source_size = static_cast<float>(size);
    run(commands, filter_, background_, nvrhi::AllSubresources, diffuse_, 0, &settings,
        sizeof(settings));
    return true;
}

}  // namespace kiln
