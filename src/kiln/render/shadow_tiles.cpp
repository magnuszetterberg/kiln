#include "kiln/render/shadow_tiles.h"

namespace kiln {
namespace {

using Input = nvrhi::BindingLayoutItem;
using Item = nvrhi::BindingSetItem;

nvrhi::TextureHandle make_states(nvrhi::IDevice* device, const char* name, uint32_t width,
                                 uint32_t height) {
    static_assert(kTileLights * 2 == 4 * 32);  // the bits of a pixel in this format
    return make_storage_texture(device, name, nvrhi::Format::RGBA32_UINT,
                                (width + kShadowTileSize - 1) / kShadowTileSize,
                                (height + kShadowTileSize - 1) / kShadowTileSize);
}

constexpr uint32_t kNoGroups[] = {0, 0, 1, 0};

// Water is level, so only solid surfaces have images of where they point and of their finish.
std::vector<Input> for_surface(ShadowTiles::Surface surface, std::vector<Input> inputs) {
    if (surface == ShadowTiles::Surface::kSolid) {
        inputs.push_back(Input::Texture_SRV(2));
        inputs.push_back(Input::Texture_SRV(8));
    }
    return inputs;
}

}  // namespace

ShadowTiles::ShadowTiles(nvrhi::IDevice* device, uint32_t width, uint32_t height, Surface surface)
    : look_(device,
            surface == Surface::kWater ? shaders::shadow_tiles_water_comp()
                                       : shaders::shadow_tiles_comp(),
            for_surface(surface, {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0),
                                  Input::Texture_SRV(1), Input::StructuredBuffer_SRV(3),
                                  Input::Texture_SRV(4), Input::StructuredBuffer_SRV(5),
                                  Input::StructuredBuffer_SRV(15), Input::Texture_SRV(29),
                                  Input::Sampler(1), Input::Sampler(2), Input::Texture_UAV(0)})),
      agree_(
          device, shaders::shadow_tiles_agree_comp(),
          {Input::PushConstants(0, sizeof(uint32_t)), Input::Texture_SRV(0), Input::Texture_UAV(0),
           Input::StructuredBuffer_UAV(1), Input::StructuredBuffer_UAV(2)}),
      search_(device,
              surface == Surface::kWater ? shaders::shadow_edges_water_comp()
                                         : shaders::shadow_edges_comp(),
              for_surface(surface, {Input::VolatileConstantBuffer(0), Input::Texture_SRV(0),
                                    Input::Texture_SRV(1), Input::StructuredBuffer_SRV(3),
                                    Input::Texture_SRV(4), Input::StructuredBuffer_SRV(5),
                                    Input::Texture_SRV(6), Input::StructuredBuffer_SRV(7),
                                    Input::StructuredBuffer_SRV(9), Input::StructuredBuffer_SRV(15),
                                    Input::Texture_SRV(29), Input::Sampler(1), Input::Sampler(2),
                                    Input::Texture_UAV(0)})),
      device_(device),
      width_(width),
      height_(height),
      surface_(surface),
      seen_(make_states(device, "seen shadow tiles", width, height)),
      tiles_(make_states(device, "shadow tiles", width, height)) {
    nvrhi::BufferDesc desc;
    desc.debugName = "unsure shadow tiles";
    desc.byteSize = uint64_t{tiles_->getDesc().width} * tiles_->getDesc().height * sizeof(uint32_t);
    desc.structStride = sizeof(uint32_t);
    desc.canHaveUAVs = true;
    desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
    desc.keepInitialState = true;
    unsure_ = create_buffer(device, desc);
    desc.debugName = "groups of shadow tiles";
    desc.byteSize = sizeof(kNoGroups);
    desc.isDrawIndirectArgs = true;
    groups_ = create_buffer(device, desc);
    make_room(1);
}

bool ShadowTiles::make_room(uint32_t lights) {
    lights_ = lights;
    constexpr uint32_t kLightsInLayer = 4;
    const uint32_t layers = lights > kLightsInLayer ? 2 : 1;
    // Lamps come and go, so it never gets smaller.
    if (edges_ && edges_->getDesc().arraySize >= layers) return false;
    nvrhi::TextureDesc desc;
    desc.width = width_;
    desc.height = height_;
    desc.arraySize = layers;
    desc.dimension = nvrhi::TextureDimension::Texture2DArray;
    desc.format = nvrhi::Format::RG32_UINT;
    desc.isUAV = true;
    desc.debugName = "shadow edges";
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    edges_ = create_texture(device_, desc);
    return true;
}

void ShadowTiles::bind(const Inputs& inputs) {
    std::vector<Item> items = {Item::ConstantBuffer(0, inputs.frame),
                               Item::Texture_SRV(0, inputs.depth),
                               Item::Texture_SRV(1, inputs.normal_roughness),
                               Item::StructuredBuffer_SRV(3, inputs.lights),
                               Item::Texture_SRV(4, inputs.shadow_maps),
                               Item::StructuredBuffer_SRV(5, inputs.shadow_views),
                               Item::StructuredBuffer_SRV(15, inputs.light_sets),
                               Item::Texture_SRV(29, inputs.cloud_shade),
                               Item::Sampler(1, inputs.shadow_sampler),
                               Item::Sampler(2, inputs.sampler),
                               Item::Texture_UAV(0, seen_)};
    if (surface_ == Surface::kSolid) {
        items.insert(items.begin(), {Item::Texture_SRV(2, inputs.surface_normals),
                                     Item::Texture_SRV(8, inputs.finishes)});
    }
    look_bindings_ = look_.bind(items);
    items.back() = Item::Texture_UAV(0, edges_);
    items.push_back(Item::Texture_SRV(6, tiles_));
    items.push_back(Item::StructuredBuffer_SRV(7, groups_));
    items.push_back(Item::StructuredBuffer_SRV(9, unsure_));
    search_bindings_ = search_.bind(items);
    agree_bindings_ =
        agree_.bind({Item::PushConstants(0, sizeof(uint32_t)), Item::Texture_SRV(0, seen_),
                     Item::Texture_UAV(0, tiles_), Item::StructuredBuffer_UAV(1, groups_),
                     Item::StructuredBuffer_UAV(2, unsure_)});
}

void ShadowTiles::run(nvrhi::ICommandList* commands) {
    if (lights_ == 0) return;
    const nvrhi::TextureDesc& size = tiles_->getDesc();
    commands->writeBuffer(groups_, kNoGroups, sizeof(kNoGroups));
    look_.run(commands, look_bindings_, size.width, size.height);
    const uint32_t all_unsure = lights_ > kTileLights ? 1 : 0;
    agree_.run(commands, agree_bindings_, size.width, size.height, 1, all_unsure);
    search_.run_indirect(commands, search_bindings_, groups_);
}

}  // namespace kiln
