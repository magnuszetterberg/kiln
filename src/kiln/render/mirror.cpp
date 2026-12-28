#include "kiln/render/mirror.h"

#include <algorithm>
#include <bit>

namespace kiln {
namespace {

// Things that look smaller than this are left out: the radius as a share of the distance.
constexpr float kSmallest = 0.004f;

}  // namespace

LiveMirror::LiveMirror(nvrhi::IDevice* device, nvrhi::IBindingLayout* material_images)
    : device_(device) {
    using Item = nvrhi::BindingLayoutItem;
    const auto make_shader = [&](const ShaderCode& code, nvrhi::ShaderType type) {
        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.debugName = code.name;
        return device->createShader(desc, code.words, code.size);
    };
    nvrhi::BindingLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::AllGraphics;
    layout.bindings = {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0),
                       Item::StructuredBuffer_SRV(1),   Item::StructuredBuffer_SRV(2),
                       Item::StructuredBuffer_SRV(3),   Item::Texture_SRV(4),
                       Item::StructuredBuffer_SRV(5),   Item::StructuredBuffer_SRV(6),
                       Item::StructuredBuffer_SRV(7),   Item::StructuredBuffer_SRV(40),
                       Item::StructuredBuffer_SRV(41)};
    for (uint32_t slot = 8; slot <= 13; ++slot) layout.bindings.push_back(Item::Texture_SRV(slot));
    layout.bindings.push_back(Item::Texture_SRV(22));
    layout.bindings.push_back(Item::Texture_SRV(29));
    for (uint32_t slot = 0; slot < 3; ++slot) layout.bindings.push_back(Item::Sampler(slot));
    layout_ = device->createBindingLayout(layout);
    nvrhi::GraphicsPipelineDesc desc;
    desc.VS = make_shader(shaders::mirror_vert(), nvrhi::ShaderType::Vertex);
    desc.PS = make_shader(shaders::mirror_frag(), nvrhi::ShaderType::Pixel);
    desc.bindingLayouts = {layout_, material_images};
    desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    desc.renderState.rasterState.frontCounterClockwise = true;
    desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Greater;
    pipeline_ =
        device->createGraphicsPipeline(desc, nvrhi::FramebufferInfo()
                                                 .addColorFormat(nvrhi::Format::RGBA16_FLOAT)
                                                 .setDepthFormat(nvrhi::Format::D32));
    finish_ =
        ComputePass(device, shaders::mirror_finish_comp(),
                    {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(uint32_t)),
                     Item::Texture_SRV(0), Item::Texture_SRV(1), Item::Texture_SRV(8),
                     Item::Sampler(2), Item::Texture_UAV(0)});
}

bool LiveMirror::sees(const RenderScene::MirrorPlace& place, const Sphere& sphere, float largest) {
    const float away = glm::distance(sphere.center, place.position) - sphere.radius;
    return away * kSmallest <= largest;
}

bool LiveMirror::update(const std::optional<RenderScene::MirrorPlace>& place) {
    place_ = place;
    const uint32_t size =
        place ? std::bit_floor(static_cast<uint32_t>(std::max(place->resolution, 16))) : size_;
    if (cube_ && size == size_) return false;
    size_ = std::max(size, 1u);
    nvrhi::TextureDesc desc;
    desc.width = size_ * 6;
    desc.height = size_;
    desc.format = nvrhi::Format::RGBA16_FLOAT;
    desc.debugName = "mirror views";
    desc.isRenderTarget = true;
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    views_ = create_texture(device_, desc);
    desc.format = nvrhi::Format::D32;
    desc.debugName = "mirror depth";
    desc.initialState = nvrhi::ResourceStates::DepthWrite;
    depth_ = create_texture(device_, desc);
    framebuffer_ = device_->createFramebuffer(
        nvrhi::FramebufferDesc().addColorAttachment(views_).setDepthAttachment(depth_));
    nvrhi::TextureDesc cube;
    cube.dimension = nvrhi::TextureDimension::TextureCube;
    cube.width = size_;
    cube.height = size_;
    cube.arraySize = 6;
    cube.mipLevels = static_cast<uint32_t>(std::bit_width(size_));
    cube.format = nvrhi::Format::RGBA16_FLOAT;
    cube.isUAV = true;
    cube.debugName = "mirror";
    cube.initialState = nvrhi::ResourceStates::ShaderResource;
    cube.keepInitialState = true;
    cube_ = create_texture(device_, cube);
    return true;
}

void LiveMirror::plan(const std::vector<SurroundingDraws::Surface>& surfaces,
                      const InstanceList& instances, const std::vector<bool>& shown,
                      std::vector<Draw>& draws, std::vector<uint32_t>& visible) {
    first_draw_ = static_cast<uint32_t>(draws.size());
    draw_count_ = 0;
    if (!place_) return;
    // Two thirds of a pixel.
    const float error = 1.3f / static_cast<float>(size_);
    SurroundingDraws pictures(surfaces, instances, shown, {kSmallest, error, 0.0f});
    const glm::vec3 place = place_->position;
    pictures.add(place, pictures.seen_from({place, place}), 0);
    pictures.write(draws, visible);
    draw_count_ = static_cast<uint32_t>(draws.size()) - first_draw_;
}

void LiveMirror::bind(const ProbeField& probes, const ProbeField::Resources& r) {
    using Item = nvrhi::BindingSetItem;
    indices_ = r.indices;
    nvrhi::BindingSetDesc desc;
    desc.bindings = {Item::ConstantBuffer(0, r.frame),
                     Item::StructuredBuffer_SRV(0, r.vertices),
                     Item::StructuredBuffer_SRV(1, r.instances),
                     Item::StructuredBuffer_SRV(2, r.materials),
                     Item::StructuredBuffer_SRV(3, r.lights),
                     Item::Texture_SRV(4, r.shadow_maps),
                     Item::StructuredBuffer_SRV(5, r.shadow_views),
                     Item::StructuredBuffer_SRV(6, r.visible),
                     Item::StructuredBuffer_SRV(7, r.heights),
                     Item::StructuredBuffer_SRV(40, r.copies),
                     Item::StructuredBuffer_SRV(41, r.copied_meshes),
                     Item::Texture_SRV(8, r.sky_background),
                     Item::Texture_SRV(9, r.sky_reflection),
                     Item::Texture_SRV(10, r.sky_diffuse),
                     Item::Texture_SRV(11, probes.irradiance()),
                     Item::Texture_SRV(12, probes.distance()),
                     Item::Texture_SRV(13, probes.reflection()),
                     Item::Texture_SRV(22, probes.places()),
                     Item::Texture_SRV(29, r.cloud_shade),
                     Item::Sampler(0, r.material_sampler),
                     Item::Sampler(1, r.shadow_sampler),
                     Item::Sampler(2, r.sky_sampler)};
    bindings_ = device_->createBindingSet(desc, layout_);
    finish_bindings_.clear();
    for (uint32_t level = 0; level < cube_->getDesc().mipLevels; ++level) {
        // Level 0 does not read the cube, but something has to be bound.
        nvrhi::ITexture* const larger = level == 0 ? r.sky_background : cube_.Get();
        const auto source =
            level == 0 ? nvrhi::AllSubresources : nvrhi::TextureSubresourceSet(level - 1, 1, 0, 6);
        finish_bindings_.push_back(
            finish_.bind({Item::ConstantBuffer(0, r.frame),
                          Item::PushConstants(1, sizeof(uint32_t)), Item::Texture_SRV(0, views_),
                          Item::Texture_SRV(1, larger, nvrhi::Format::UNKNOWN, source),
                          Item::Texture_SRV(8, r.sky_background), Item::Sampler(2, r.sky_sampler),
                          Item::Texture_UAV(0, cube_, nvrhi::Format::UNKNOWN,
                                            nvrhi::TextureSubresourceSet(level, 1, 0, 6),
                                            nvrhi::TextureDimension::Texture2DArray)}));
    }
}

void LiveMirror::render(nvrhi::ICommandList* commands, nvrhi::IDescriptorTable* material_images,
                        nvrhi::IBuffer* draws) {
    if (!place_) return;
    commands->clearTextureFloat(views_, nvrhi::AllSubresources, nvrhi::Color(0.0f));
    commands->clearDepthStencilTexture(depth_, nvrhi::AllSubresources, true, 0.0f, false, 0);
    if (draw_count_ > 0) {
        nvrhi::GraphicsState state;
        state.pipeline = pipeline_;
        state.framebuffer = framebuffer_;
        state.bindings = {bindings_, material_images};
        state.indexBuffer = {indices_, nvrhi::Format::R32_UINT, 0};
        state.indirectParams = draws;
        state.viewport.addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(size_ * 6), static_cast<float>(size_)));
        commands->setGraphicsState(state);
        commands->drawIndexedIndirect(first_draw_ * static_cast<uint32_t>(sizeof(Draw)),
                                      draw_count_);
    }
    for (uint32_t level = 0; level < finish_bindings_.size(); ++level) {
        const uint32_t size = std::max(size_ >> level, 1u);
        finish_.run(commands, finish_bindings_[level], size, size, 6, level);
    }
}

}  // namespace kiln
