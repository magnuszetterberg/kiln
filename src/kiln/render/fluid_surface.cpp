#include "kiln/render/fluid_surface.h"

#include <vector>

namespace kiln {
namespace {

constexpr uint32_t kMostFluids = 64;
constexpr float kDropRadius = 0.7f;  // in cells. Drops are half a cell apart in calm water
// Drops are drawn at half the size of the picture. The surface that comes of them is smooth, so
// this is hard to see.
constexpr uint32_t kSmaller = 2;
constexpr float kLeastPixels = 0.7f;  // smaller drops would be missed between pixels

// Must match fluid_surface.glsl.
struct GpuLook {
    glm::vec4 corner_cell;
    glm::vec4 color_clarity;
    glm::vec4 size_ahead;
    glm::vec4 more;
};
struct DropJob {
    uint32_t look;
    float least;
};
struct SmoothJob {
    glm::ivec2 way;
    float pixels;
    float radius;
    float wide;
    uint32_t is_first;
};

nvrhi::TextureHandle make_target(nvrhi::IDevice* device, const char* name, nvrhi::Format format,
                                 const nvrhi::TextureDesc& like, bool is_storage) {
    nvrhi::TextureDesc desc;
    desc.width = (like.width + kSmaller - 1) / kSmaller;
    desc.height = (like.height + kSmaller - 1) / kSmaller;
    desc.format = format;
    desc.isRenderTarget = true;
    desc.isUAV = is_storage;
    desc.debugName = name;
    desc.clearValue = nvrhi::Color(0.0f);
    desc.useClearValue = true;
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return create_texture(device, desc);
}

}  // namespace

FluidSurface::FluidSurface(nvrhi::IDevice* device, nvrhi::ITexture* picture,
                           nvrhi::ITexture* velocity, nvrhi::ITexture* depth)
    : device_(device), depth_(depth) {
    const nvrhi::TextureDesc& like = depth->getDesc();
    solid_depth_ =
        make_target(device, "solid depth for fluids", nvrhi::Format::R32_FLOAT, like, true);
    near_ = make_target(device, "fluid nearness", nvrhi::Format::R32_FLOAT, like, false);
    sums_ = make_target(device, "fluid sums", nvrhi::Format::RGBA16_FLOAT, like, false);
    for (nvrhi::TextureHandle& texture : distance_) {
        texture = make_target(device, "fluid distance", nvrhi::Format::R32_FLOAT, like, true);
    }
    reflected_ = make_target(device, "fluid reflections", nvrhi::Format::RGBA16_FLOAT, like, false);
    diffuse_ = make_target(device, "fluid light", nvrhi::Format::RGBA16_FLOAT, like, false);
    shape_ = make_target(device, "fluid shape", nvrhi::Format::RGBA16_FLOAT, like, true);
    nvrhi::BufferDesc looks;
    looks.debugName = "fluid looks";
    looks.structStride = sizeof(GpuLook);
    looks.byteSize = kMostFluids * sizeof(GpuLook);
    looks.initialState = nvrhi::ResourceStates::ShaderResource;
    looks.keepInitialState = true;
    looks_ = create_buffer(device, looks);

    const auto make_shader = [&](const ShaderCode& code, nvrhi::ShaderType type) {
        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.debugName = code.name;
        return device->createShader(desc, code.words, code.size);
    };
    using Item = nvrhi::BindingLayoutItem;
    nvrhi::BindingLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::AllGraphics;
    layout.bindings = {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(DropJob)),
                       Item::Texture_SRV(21), Item::StructuredBuffer_SRV(40),
                       Item::StructuredBuffer_SRV(41)};
    drop_layout_ = device->createBindingLayout(layout);
    layout.bindings = {Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(3),
                       Item::Texture_SRV(4), Item::StructuredBuffer_SRV(5)};
    for (uint32_t slot = 8; slot <= 13; ++slot) layout.bindings.push_back(Item::Texture_SRV(slot));
    for (const uint32_t slot : {15u, 16u, 40u}) {
        layout.bindings.push_back(Item::StructuredBuffer_SRV(slot));
    }
    for (const uint32_t slot : {17u, 20u, 21u, 22u, 29u, 32u, 33u, 34u, 35u}) {
        layout.bindings.push_back(Item::Texture_SRV(slot));
    }
    for (uint32_t slot = 1; slot <= 2; ++slot) layout.bindings.push_back(Item::Sampler(slot));
    surface_layout_ = device->createBindingLayout(layout);

    drop_target_ = device->createFramebuffer(
        nvrhi::FramebufferDesc().addColorAttachment(near_).addColorAttachment(sums_));
    light_target_ = device->createFramebuffer(
        nvrhi::FramebufferDesc().addColorAttachment(reflected_).addColorAttachment(diffuse_));
    surface_target_ = device->createFramebuffer(nvrhi::FramebufferDesc()
                                                    .addColorAttachment(picture)
                                                    .addColorAttachment(velocity)
                                                    .setDepthAttachment(depth));
    nvrhi::GraphicsPipelineDesc desc;
    desc.VS = make_shader(shaders::fluid_drop_vert(), nvrhi::ShaderType::Vertex);
    desc.PS = make_shader(shaders::fluid_drop_frag(), nvrhi::ShaderType::Pixel);
    desc.bindingLayouts = {drop_layout_};
    desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    desc.renderState.depthStencilState.depthTestEnable = false;
    desc.renderState.depthStencilState.depthWriteEnable = false;
    for (uint32_t target = 0; target < 2; ++target) {
        nvrhi::BlendState::RenderTarget& blend = desc.renderState.blendState.targets[target];
        blend.blendEnable = true;
        blend.srcBlend = blend.srcBlendAlpha = nvrhi::BlendFactor::One;
        blend.destBlend = blend.destBlendAlpha = nvrhi::BlendFactor::One;
        blend.blendOp = blend.blendOpAlpha =
            target == 0 ? nvrhi::BlendOp::Max : nvrhi::BlendOp::Add;
    }
    drop_pipeline_ = device->createGraphicsPipeline(desc, drop_target_->getFramebufferInfo());

    nvrhi::GraphicsPipelineDesc surface;
    surface.VS = make_shader(shaders::fullscreen_vert(), nvrhi::ShaderType::Vertex);
    surface.PS = make_shader(shaders::fluid_surface_frag(), nvrhi::ShaderType::Pixel);
    surface.bindingLayouts = {surface_layout_};
    surface.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    surface.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Greater;
    surface_pipeline_ =
        device->createGraphicsPipeline(surface, surface_target_->getFramebufferInfo());

    surface.PS = make_shader(shaders::fluid_light_frag(), nvrhi::ShaderType::Pixel);
    surface.renderState.depthStencilState.depthTestEnable = false;
    surface.renderState.depthStencilState.depthWriteEnable = false;
    light_pipeline_ = device->createGraphicsPipeline(surface, light_target_->getFramebufferInfo());
    surface.PS = make_shader(shaders::fluid_light_area_frag(), nvrhi::ShaderType::Pixel);
    area_light_pipeline_ =
        device->createGraphicsPipeline(surface, light_target_->getFramebufferInfo());

    behind_ = ComputePass(device, shaders::fluid_behind_comp(),
                          {Item::Texture_SRV(0), Item::Texture_UAV(0)});
    behind_bindings_ = behind_.bind({nvrhi::BindingSetItem::Texture_SRV(0, depth),
                                     nvrhi::BindingSetItem::Texture_UAV(0, solid_depth_)});

    smooth_ = ComputePass(
        device, shaders::fluid_smooth_comp(),
        {Item::PushConstants(0, sizeof(SmoothJob)), Item::Texture_SRV(0), Item::Texture_UAV(0)});
    const std::array<nvrhi::ITexture*, 3> chain{near_, distance_[0], distance_[1]};
    using Resource = nvrhi::BindingSetItem;
    for (size_t i = 0; i < smooth_bindings_.size(); ++i) {
        smooth_bindings_[i] = smooth_.bind({Resource::PushConstants(0, sizeof(SmoothJob)),
                                            Resource::Texture_SRV(0, chain[i]),
                                            Resource::Texture_UAV(0, chain[i + 1])});
    }
    slope_ = ComputePass(device, shaders::fluid_slope_comp(),
                         {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(float)),
                          Item::Texture_SRV(1), Item::Texture_SRV(2), Item::Texture_UAV(0)});
}

bool FluidSurface::ready() const {
    return drop_pipeline_ && light_pipeline_ && area_light_pipeline_ && behind_.ready() &&
           surface_pipeline_ && smooth_.ready() && slope_.ready();
}

void FluidSurface::bind(const ProbeField& probes, const ProbeField::Resources& around,
                        const Resources& r) {
    using Item = nvrhi::BindingSetItem;
    frame_ = around.frame;
    nvrhi::BindingSetDesc desc;
    desc.bindings = {Item::ConstantBuffer(0, around.frame),
                     Item::StructuredBuffer_SRV(3, around.lights),
                     Item::Texture_SRV(4, around.shadow_maps),
                     Item::StructuredBuffer_SRV(5, around.shadow_views),
                     Item::Texture_SRV(8, around.sky_background),
                     Item::Texture_SRV(9, around.sky_reflection),
                     Item::Texture_SRV(10, around.sky_diffuse),
                     Item::Texture_SRV(11, probes.irradiance()),
                     Item::Texture_SRV(12, probes.distance()),
                     Item::Texture_SRV(13, probes.reflection()),
                     Item::StructuredBuffer_SRV(15, r.light_sets),
                     Item::StructuredBuffer_SRV(16, r.area_light_table),
                     Item::StructuredBuffer_SRV(40, looks_),
                     Item::Texture_SRV(17, r.mirror),
                     Item::Texture_SRV(20, r.behind),
                     Item::Texture_SRV(21, solid_depth_),
                     Item::Texture_SRV(22, probes.places()),
                     Item::Texture_SRV(29, around.cloud_shade),
                     Item::Texture_SRV(32, shape_),
                     Item::Texture_SRV(33, sums_),
                     Item::Texture_SRV(34, reflected_),
                     Item::Texture_SRV(35, diffuse_),
                     Item::Sampler(1, around.shadow_sampler),
                     Item::Sampler(2, around.sky_sampler)};
    surface_bindings_ = device_->createBindingSet(desc, surface_layout_);
    // The light cannot read the images that it is drawn into.
    for (nvrhi::BindingSetItem& item : desc.bindings) {
        if (item.resourceHandle == reflected_ || item.resourceHandle == diffuse_) {
            item.resourceHandle = sums_;
        }
    }
    light_bindings_ = device_->createBindingSet(desc, surface_layout_);
    slope_bindings_ =
        slope_.bind({Item::ConstantBuffer(0, around.frame), Item::PushConstants(1, sizeof(float)),
                     Item::Texture_SRV(1, distance_[1]), Item::Texture_SRV(2, solid_depth_),
                     Item::Texture_UAV(0, shape_)});
}

void FluidSurface::render(nvrhi::ICommandList* commands, const Fluids& fluids, float pixels,
                          float seconds, const nvrhi::Rect& area, bool has_area_lights) {
    if (fluids.volumes().empty()) return;
    std::vector<GpuLook> looks;
    drop_bindings_.clear();
    float radius = 0.0f;
    for (const Fluids::Volume& volume : fluids.volumes()) {
        if (looks.size() == kMostFluids) break;
        using Item = nvrhi::BindingSetItem;
        nvrhi::BindingSetDesc desc;
        desc.bindings = {Item::ConstantBuffer(0, frame_), Item::PushConstants(1, sizeof(DropJob)),
                         Item::Texture_SRV(21, solid_depth_),
                         Item::StructuredBuffer_SRV(40, looks_),
                         Item::StructuredBuffer_SRV(41, volume.particles[volume.turn])};
        drop_bindings_.push_back(device_->createBindingSet(desc, drop_layout_));
        const float drop = kDropRadius * volume.cell;
        radius = std::max(radius, drop);
        // The sum of all drops is as thick as their water: each has a quarter of a cell.
        const float thick =
            volume.cell * volume.cell * volume.cell / 4.0f * 3.0f / (3.14159265f * drop * drop);
        looks.push_back({glm::vec4(volume.corner, volume.cell),
                         glm::vec4(volume.settings.color, volume.settings.clarity),
                         glm::vec4(glm::vec3(volume.tiles * 4u) * volume.cell, fluids.ahead()),
                         {drop, 0.0f, seconds, thick}});
    }
    for (GpuLook& look : looks) look.more.y = static_cast<float>(looks.size());
    commands->writeBuffer(looks_, looks.data(), looks.size() * sizeof(GpuLook));
    const nvrhi::TextureDesc& size = near_->getDesc();
    behind_.run(commands, behind_bindings_, size.width, size.height);
    commands->clearTextureFloat(near_, nvrhi::AllSubresources, nvrhi::Color(0.0f));
    commands->clearTextureFloat(sums_, nvrhi::AllSubresources, nvrhi::Color(0.0f));
    nvrhi::ViewportState small;
    small.addViewport(
        nvrhi::Viewport(static_cast<float>(size.width), static_cast<float>(size.height)));
    constexpr int kPart = static_cast<int>(kSmaller);
    small.addScissorRect({area.minX / kPart, (area.maxX + kPart - 1) / kPart, area.minY / kPart,
                          (area.maxY + kPart - 1) / kPart});
    const float small_pixels = pixels / static_cast<float>(kSmaller);
    for (uint32_t i = 0; i < drop_bindings_.size(); ++i) {
        nvrhi::GraphicsState state;
        state.pipeline = drop_pipeline_;
        state.framebuffer = drop_target_;
        state.bindings = {drop_bindings_[i]};
        state.viewport = small;
        state.indirectParams = fluids.volumes()[i].draws;
        commands->setGraphicsState(state);
        const DropJob job{i, kLeastPixels / small_pixels};
        commands->setPushConstants(&job, sizeof(job));
        commands->drawIndirect(0);
    }
    SmoothJob job{{1, 0}, small_pixels, radius, 3.0f, 1};
    smooth_.run(commands, smooth_bindings_[0], size.width, size.height, 1, job);
    job.way = {0, 1};
    job.is_first = 0;
    smooth_.run(commands, smooth_bindings_[1], size.width, size.height, 1, job);
    slope_.run(commands, slope_bindings_, size.width, size.height, 1, radius);
    nvrhi::GraphicsState light;
    light.pipeline = has_area_lights ? area_light_pipeline_ : light_pipeline_;
    light.framebuffer = light_target_;
    light.bindings = {light_bindings_};
    light.viewport = small;
    commands->setGraphicsState(light);
    commands->draw(nvrhi::DrawArguments().setVertexCount(3));
    const nvrhi::TextureDesc& full = depth_->getDesc();
    nvrhi::ViewportState viewport;
    viewport.addViewport(
        nvrhi::Viewport(static_cast<float>(full.width), static_cast<float>(full.height)));
    viewport.addScissorRect(area);
    nvrhi::GraphicsState state;
    state.pipeline = surface_pipeline_;
    state.framebuffer = surface_target_;
    state.bindings = {surface_bindings_};
    state.viewport = viewport;
    commands->setGraphicsState(state);
    commands->draw(nvrhi::DrawArguments().setVertexCount(3));
}

}  // namespace kiln
