#include "kiln/render/lens.h"

#include <algorithm>

namespace kiln {
namespace {

using Input = nvrhi::BindingLayoutItem;
using Item = nvrhi::BindingSetItem;

constexpr nvrhi::Format kFormat = nvrhi::Format::RGBA16_FLOAT;
constexpr uint32_t kTile = 16;  // must match lens.glsl

}  // namespace

Lens::Lens(nvrhi::IDevice* device, uint32_t width, uint32_t height)
    : device_(device),
      width_(width),
      height_(height),
      tiles_pass_(device, shaders::lens_tiles_comp(),
                  {Input::VolatileConstantBuffer(0), Input::PushConstants(1, sizeof(uint32_t)),
                   Input::Texture_SRV(0), Input::Texture_SRV(1), Input::Texture_SRV(2),
                   Input::Texture_UAV(0)}),
      shrink_pass_(device, shaders::lens_shrink_comp(),
                   {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0), Input::Texture_SRV(1),
                    Input::Texture_SRV(2), Input::Sampler(0), Input::Texture_UAV(0)}),
      blur_pass_(device, shaders::lens_blur_comp(),
                 {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0), Input::Texture_SRV(1),
                  Input::Sampler(0), Input::Texture_UAV(0)}),
      combine_pass_(
          device, shaders::lens_combine_comp(),
          {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0), Input::Texture_SRV(1),
           Input::Texture_SRV(2), Input::Texture_SRV(3), Input::Sampler(0), Input::Texture_UAV(0)}),
      motion_pass_(device, shaders::lens_motion_comp(),
                   {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0), Input::Texture_SRV(1),
                    Input::Texture_SRV(2), Input::Texture_SRV(3), Input::Sampler(0),
                    Input::Texture_UAV(0)}) {
    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
    sampler_ = device->createSampler(sampler);
}

bool Lens::ready() const {
    return tiles_pass_.ready() && shrink_pass_.ready() && blur_pass_.ready() &&
           combine_pass_.ready() && motion_pass_.ready();
}

void Lens::make_targets() {
    if (tiles_) return;
    const auto make = [&](const char* name, uint32_t divisor) {
        return make_storage_texture(device_, name, kFormat,
                                    std::max((width_ + divisor - 1) / divisor, 1u),
                                    std::max((height_ + divisor - 1) / divisor, 1u));
    };
    raw_tiles_ = make("raw lens tiles", kTile);
    tiles_ = make("lens tiles", kTile);
    half_picture_ = make("half picture", 2);
    blurry_ = make("out of focus", 2);
    focused_ = make("focused picture", 1);
    smeared_ = make("exposed picture", 1);
}

void Lens::bind(const Inputs& inputs, bool focus, bool motion) {
    find_tiles_ = nullptr;
    shrink_ = nullptr;
    motion_ = nullptr;
    result_ = inputs.picture;
    if (!focus && !motion) return;
    make_targets();
    const Item frame = Item::ConstantBuffer(0, inputs.frame);
    const Item depth = Item::Texture_SRV(0, inputs.depth);
    const Item velocity = Item::Texture_SRV(1, inputs.velocity);
    const Item sampler = Item::Sampler(0, sampler_);
    const Item step = Item::PushConstants(1, sizeof(uint32_t));
    // The first step reads no tiles, but needs something there that it does not write to.
    find_tiles_ = tiles_pass_.bind({frame, step, depth, velocity, Item::Texture_SRV(2, tiles_),
                                    Item::Texture_UAV(0, raw_tiles_)});
    spread_tiles_ =
        tiles_pass_.bind({frame, step, depth, velocity, Item::Texture_SRV(2, raw_tiles_),
                          Item::Texture_UAV(0, tiles_)});
    if (focus) {
        shrink_ = shrink_pass_.bind({frame, depth, velocity, Item::Texture_SRV(2, inputs.picture),
                                     sampler, Item::Texture_UAV(0, half_picture_)});
        blur_ =
            blur_pass_.bind({frame, Item::Texture_SRV(0, half_picture_),
                             Item::Texture_SRV(1, tiles_), sampler, Item::Texture_UAV(0, blurry_)});
        combine_ = combine_pass_.bind({frame, depth, velocity, Item::Texture_SRV(2, inputs.picture),
                                       Item::Texture_SRV(3, blurry_), sampler,
                                       Item::Texture_UAV(0, focused_)});
        result_ = focused_;
    }
    if (motion) {
        motion_ = motion_pass_.bind({frame, depth, velocity, Item::Texture_SRV(2, result_),
                                     Item::Texture_SRV(3, tiles_), sampler,
                                     Item::Texture_UAV(0, smeared_)});
        result_ = smeared_;
    }
}

void Lens::run(nvrhi::ICommandList* commands) {
    if (!find_tiles_) return;
    const nvrhi::TextureDesc& tiles = tiles_->getDesc();
    tiles_pass_.run(commands, find_tiles_, tiles.width, tiles.height, 1, uint32_t{0});
    tiles_pass_.run(commands, spread_tiles_, tiles.width, tiles.height, 1, uint32_t{1});
    if (shrink_) {
        const nvrhi::TextureDesc& half = blurry_->getDesc();
        shrink_pass_.run(commands, shrink_, half.width, half.height);
        blur_pass_.run(commands, blur_, half.width, half.height);
        combine_pass_.run(commands, combine_, width_, height_);
    }
    if (motion_) motion_pass_.run(commands, motion_, width_, height_);
}

}  // namespace kiln
