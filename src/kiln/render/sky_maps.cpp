#include "kiln/render/sky_maps.h"

#include <algorithm>
#include <bit>
#include <glm/gtc/packing.hpp>
#include <utility>
#include <vector>

#include "kiln/render/shaders.h"

namespace kiln {
namespace {

constexpr uint32_t kMaxBackgroundSize = 1024;
constexpr uint32_t kMaxReflectionSize = 256;
constexpr uint32_t kMinReflectionSize = 8;
constexpr uint32_t kDiffuseSize = 32;
constexpr uint32_t kPaintedSize = 128;
constexpr size_t kMaxEarlier = 11;  // about 70 MB each for a large image

// Must match sky_filter.comp.
enum class Kind : uint32_t { kCopy, kReflection, kDiffuse };
}  // namespace

struct SkyMaps::FilterSettings {
    Kind kind;
    float roughness = 0.0f;
    float source_size = 1.0f;
    float level = 0.0f;
};

namespace {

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
    return create_texture(device, desc);
}

}  // namespace

SkyMaps::SkyMaps(nvrhi::IDevice* device) : device_(device) {
    using Item = nvrhi::BindingLayoutItem;
    project_ = ComputePass(device, shaders::sky_project_comp(),
                           {Item::Texture_SRV(0), Item::Sampler(0), Item::Texture_UAV(0)});
    filter_ = ComputePass(device, shaders::sky_filter_comp(),
                          {Item::PushConstants(0, sizeof(FilterSettings)), Item::Texture_SRV(0),
                           Item::Sampler(0), Item::Texture_UAV(0)});

    blend_ = ComputePass(
        device, shaders::sky_blend_comp(),
        {Item::PushConstants(0, sizeof(float)), Item::Texture_SRV(0), Item::Texture_UAV(0)});

    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
    sampler_ = device->createSampler(sampler);
    sampler.addressU = nvrhi::SamplerAddressMode::Wrap;
    panorama_sampler_ = device->createSampler(sampler);
}

float SkyMaps::reflection_levels() const {
    return static_cast<float>(shown().reflection->getDesc().mipLevels);
}

void SkyMaps::run(nvrhi::ICommandList* commands, const ComputePass& pass, nvrhi::ITexture* source,
                  nvrhi::TextureSubresourceSet source_levels, nvrhi::ITexture* result,
                  uint32_t level, const FilterSettings* settings) {
    using Item = nvrhi::BindingSetItem;
    std::vector<Item> items = {Item::Texture_SRV(0, source, nvrhi::Format::UNKNOWN, source_levels),
                               Item::Sampler(0, settings != nullptr ? sampler_ : panorama_sampler_),
                               Item::Texture_UAV(0, result, nvrhi::Format::UNKNOWN,
                                                 nvrhi::TextureSubresourceSet(level, 1, 0, 6),
                                                 nvrhi::TextureDimension::Texture2DArray)};
    if (settings != nullptr) items.push_back(Item::PushConstants(0, sizeof(FilterSettings)));
    const nvrhi::BindingSetHandle bindings = pass.bind(items);
    const uint32_t size = std::max(result->getDesc().width >> level, 1u);
    if (settings != nullptr) {
        pass.run(commands, bindings, size, size, 6, *settings);
    } else {
        pass.run(commands, bindings, size, size, 6);
    }
}

SkyMaps::Maps SkyMaps::make_maps(uint32_t size) const {
    const uint32_t reflection_size = std::min(size, kMaxReflectionSize);
    return {nullptr, make_cube(device_, "sky", size, static_cast<uint32_t>(std::bit_width(size))),
            make_cube(device_, "sky reflection", reflection_size,
                      static_cast<uint32_t>(std::bit_width(reflection_size / kMinReflectionSize))),
            make_cube(device_, "sky diffuse", kDiffuseSize, 1)};
}

void SkyMaps::shrink(nvrhi::ICommandList* commands, const Maps& maps) {
    for (uint32_t level = 1; level < maps.background->getDesc().mipLevels; ++level) {
        const FilterSettings copy{Kind::kCopy};
        run(commands, filter_, maps.background, nvrhi::TextureSubresourceSet(level - 1, 1, 0, 6),
            maps.background, level, &copy);
    }
}

void SkyMaps::reflect(nvrhi::ICommandList* commands, const Maps& maps, uint32_t level) {
    const uint32_t size = maps.background->getDesc().width;
    const nvrhi::TextureDesc& reflection = maps.reflection->getDesc();
    FilterSettings settings{Kind::kReflection};
    settings.source_size = static_cast<float>(size);
    if (level == 0) {
        settings.kind = Kind::kCopy;
        settings.level = static_cast<float>(std::bit_width(size / reflection.width) - 1);
    } else {
        settings.roughness =
            static_cast<float>(level) / static_cast<float>(reflection.mipLevels - 1);
    }
    run(commands, filter_, maps.background, nvrhi::AllSubresources, maps.reflection, level,
        &settings);
}

void SkyMaps::spread(nvrhi::ICommandList* commands, const Maps& maps) {
    FilterSettings settings{Kind::kDiffuse};
    settings.source_size = static_cast<float>(maps.background->getDesc().width);
    run(commands, filter_, maps.background, nvrhi::AllSubresources, maps.diffuse, 0, &settings);
}

void SkyMaps::approach(nvrhi::ICommandList* commands, float share) {
    using Item = nvrhi::BindingSetItem;
    // The textures that are shown stay the same, so that nothing that reads them has to know.
    const std::pair<nvrhi::ITexture*, nvrhi::ITexture*> pairs[] = {
        {next_.background, painted_.background},
        {next_.reflection, painted_.reflection},
        {next_.diffuse, painted_.diffuse}};
    for (const auto& [from, to] : pairs) {
        for (uint32_t level = 0; level < from->getDesc().mipLevels; ++level) {
            const nvrhi::TextureSubresourceSet part(level, 1, 0, 6);
            constexpr auto kArray = nvrhi::TextureDimension::Texture2DArray;
            const nvrhi::BindingSetHandle bindings =
                blend_.bind({Item::PushConstants(0, sizeof(float)),
                             Item::Texture_SRV(0, from, nvrhi::Format::UNKNOWN, part, kArray),
                             Item::Texture_UAV(0, to, nvrhi::Format::UNKNOWN, part, kArray)});
            const uint32_t size = std::max(from->getDesc().width >> level, 1u);
            blend_.run(commands, bindings, size, size, 6, share);
        }
    }
}

bool SkyMaps::show_painted(nvrhi::ICommandList* commands) {
    if (shows_painted_) return false;
    shows_painted_ = true;
    if (!painted_.background) {
        painted_ = make_maps(kPaintedSize);
        next_ = make_maps(kPaintedSize);
        canvas_ = make_maps(kPaintedSize);
        // All of them, not only those that are shown: when new textures are written and read level
        // by level within one frame, NVIDIA's driver 620.70 gives black, so the sky had no light.
        for (const Maps* maps : {&painted_, &next_, &canvas_}) {
            for (nvrhi::ITexture* map :
                 {maps->background.Get(), maps->reflection.Get(), maps->diffuse.Get()}) {
                commands->clearTextureFloat(map, nvrhi::AllSubresources, nvrhi::Color(0.0f));
            }
        }
    }
    return true;
}

void SkyMaps::repaint(nvrhi::ICommandList* commands, const Paint& paint, Repaint amount) {
    if (amount == Repaint::kNothing) return;
    const bool at_once = amount == Repaint::kAll;
    const uint32_t levels = canvas_.reflection->getDesc().mipLevels;
    const uint32_t last = 6 + levels;
    if (at_once) painted_steps_ = 0;
    for (uint32_t i = 0; i < (at_once ? last + 1 : 1); ++i) {
        const uint32_t step = painted_steps_;
        painted_steps_ = (step + 1) % (last + 1);
        if (step < 6) {
            paint(canvas_.background, step);
        } else if (step < last) {
            if (step == 6) shrink(commands, canvas_);
            reflect(commands, canvas_, step - 6);
        } else {
            spread(commands, canvas_);
        }
        // Equal steps, so that things in a reflection move evenly.
        if (!at_once) approach(commands, 1.0f / static_cast<float>(last + 1 - step));
        if (step == last) std::swap(canvas_, next_);
    }
    if (at_once) approach(commands, 1.0f);
}

bool SkyMaps::update(nvrhi::ICommandList* commands, const std::shared_ptr<const Sky>& sky) {
    const bool was_painted = std::exchange(shows_painted_, false);
    if (maps_.background && sky == maps_.sky) return was_painted;
    if (maps_.background) earlier_.insert(earlier_.begin(), std::move(maps_));
    const auto found = std::find_if(earlier_.begin(), earlier_.end(),
                                    [&](const Maps& maps) { return maps.sky == sky; });
    if (found != earlier_.end()) {
        maps_ = std::move(*found);
        earlier_.erase(found);
        return true;
    }
    // Nobody else has these any more, because their file has changed.
    std::erase_if(earlier_, [](const Maps& maps) {
        return maps.sky != nullptr && maps.sky.use_count() == 1;
    });
    if (earlier_.size() > kMaxEarlier) earlier_.pop_back();
    maps_ = {sky, nullptr, nullptr, nullptr};
    if (sky == nullptr) {
        maps_.background = make_cube(device_, "white sky", 1, 1);
        commands->clearTextureFloat(maps_.background, nvrhi::AllSubresources, nvrhi::Color(1.0f));
        maps_.reflection = maps_.background;
        maps_.diffuse = maps_.background;
        return true;
    }

    nvrhi::TextureDesc desc;
    desc.width = sky->width;
    desc.height = sky->height;
    desc.format = nvrhi::Format::RGBA16_FLOAT;
    desc.debugName = "panorama";
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    const nvrhi::TextureHandle panorama = create_texture(device_, desc);
    std::vector<uint64_t> pixels;
    pixels.reserve(sky->pixels.size());
    for (const glm::vec3& pixel : sky->pixels) {
        pixels.push_back(glm::packHalf4x16(glm::vec4(pixel, 1.0f)));
    }
    commands->writeTexture(panorama, 0, 0, pixels.data(), size_t{sky->width} * sizeof(uint64_t));

    const uint32_t size =
        std::clamp(std::bit_ceil(sky->width / 4), kMinReflectionSize, kMaxBackgroundSize);
    maps_ = make_maps(size);
    maps_.sky = sky;
    run(commands, project_, panorama, nvrhi::AllSubresources, maps_.background, 0, nullptr);
    shrink(commands, maps_);
    for (uint32_t level = 0; level < maps_.reflection->getDesc().mipLevels; ++level) {
        reflect(commands, maps_, level);
    }
    spread(commands, maps_);
    return true;
}

}  // namespace kiln
