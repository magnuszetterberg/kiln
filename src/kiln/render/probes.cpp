#include "kiln/render/probes.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "kiln/render/shaders.h"

namespace kiln {
namespace {

// Must match probe_layout.glsl.
constexpr uint32_t kProbesPerRow = 128;
constexpr uint32_t kFaceSize = 12;
constexpr uint32_t kIrradianceTile = 8;
constexpr uint32_t kDetailTile = 16;
constexpr uint32_t kGroupSize = 8;

// Must match probe_blend.comp.
enum Kind : uint32_t { kIrradiance, kReflection, kDistance, kKindCount };

// Limits on the work in one frame, so that it stays short.
constexpr uint64_t kVerticesPerFrame = 2'000'000;
constexpr uint32_t kUpdatesPerFrame = 256;
// After this many bounces, the rest is too weak to see.
constexpr uint32_t kBounces = 24;

struct CaptureConstants {
    uint32_t first_probe;
    uint32_t probe_count;
    glm::vec2 target_size;
};
struct BlendConstants {
    uint32_t first_probe;
    uint32_t kind;
};

uint32_t group_count(uint32_t size) {
    return (size + kGroupSize - 1) / kGroupSize;
}

}  // namespace

ProbeField::Grid ProbeField::make_grid(const RenderScene::ProbeVolume& volume) {
    Grid grid;
    grid.spacing = std::max(volume.spacing, 0.01f);
    for (;; grid.spacing *= 1.1f) {
        // Two probes in each direction are needed to have something in between.
        const glm::vec3 steps = glm::max(glm::ceil(volume.size / grid.spacing - 0.001f), 1.0f);
        if ((steps.x + 1.0f) * (steps.y + 1.0f) * (steps.z + 1.0f) >
            static_cast<float>(kMaxProbes)) {
            continue;
        }
        grid.counts = glm::uvec3(steps) + 1u;
        grid.origin = volume.center - steps * grid.spacing * 0.5f;
        return grid;
    }
}

ProbeField::ProbeField(nvrhi::IDevice* device, nvrhi::IBindingLayout* material_images)
    : device_(device) {
    using Item = nvrhi::BindingLayoutItem;
    const auto make_layout = [&](nvrhi::ShaderType visibility, const std::vector<Item>& items) {
        nvrhi::BindingLayoutDesc desc;
        desc.visibility = visibility;
        desc.bindings = items;
        return device->createBindingLayout(desc);
    };
    const auto make_shader = [&](const ShaderCode& code, nvrhi::ShaderType type) {
        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.debugName = code.name;
        return device->createShader(desc, code.words, code.size);
    };
    const auto make_compute = [&](const ShaderCode& code, nvrhi::IBindingLayout* layout) {
        nvrhi::ComputePipelineDesc desc;
        desc.CS = make_shader(code, nvrhi::ShaderType::Compute);
        desc.bindingLayouts = {layout};
        return device->createComputePipeline(desc);
    };

    capture_layout_ = make_layout(
        nvrhi::ShaderType::AllGraphics,
        {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(CaptureConstants)),
         Item::StructuredBuffer_SRV(0), Item::StructuredBuffer_SRV(1),
         Item::StructuredBuffer_SRV(2), Item::Sampler(0)});
    nvrhi::GraphicsPipelineDesc capture;
    capture.VS = make_shader(shaders::probe_capture_vert(), nvrhi::ShaderType::Vertex);
    capture.PS = make_shader(shaders::probe_capture_frag(), nvrhi::ShaderType::Pixel);
    capture.bindingLayouts = {capture_layout_, material_images};
    capture.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    capture.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Greater;
    const nvrhi::FramebufferInfo targets = nvrhi::FramebufferInfo()
                                               .addColorFormat(nvrhi::Format::RGBA8_UNORM)
                                               .addColorFormat(nvrhi::Format::RG16_SNORM)
                                               .addColorFormat(nvrhi::Format::R11G11B10_FLOAT)
                                               .addColorFormat(nvrhi::Format::R32_FLOAT)
                                               .setDepthFormat(nvrhi::Format::D32);
    capture_pipeline_ = device->createGraphicsPipeline(capture, targets);
    capture.VS = make_shader(shaders::probe_clear_vert(), nvrhi::ShaderType::Vertex);
    capture.PS = make_shader(shaders::probe_clear_frag(), nvrhi::ShaderType::Pixel);
    capture.bindingLayouts = {capture_layout_};
    capture.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Always;
    clear_pipeline_ = device->createGraphicsPipeline(capture, targets);

    std::vector<Item> relight = {
        Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(uint32_t)),
        Item::StructuredBuffer_SRV(3), Item::Texture_SRV(4), Item::StructuredBuffer_SRV(5)};
    for (uint32_t slot = 8; slot <= 17; ++slot) relight.push_back(Item::Texture_SRV(slot));
    relight.push_back(Item::Sampler(1));
    relight.push_back(Item::Sampler(2));
    relight.push_back(Item::Texture_UAV(0));
    relight_layout_ = make_layout(nvrhi::ShaderType::Compute, relight);
    relight_pipeline_ = make_compute(shaders::probe_relight_comp(), relight_layout_);

    blend_layout_ = make_layout(
        nvrhi::ShaderType::Compute,
        {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(BlendConstants)),
         Item::Texture_SRV(0), Item::Texture_SRV(1), Item::Texture_UAV(0)});
    blend_pipeline_ = make_compute(shaders::probe_blend_comp(), blend_layout_);
}

bool ProbeField::ready() const {
    return capture_pipeline_ && clear_pipeline_ && relight_pipeline_ && blend_pipeline_;
}

void ProbeField::make_textures(nvrhi::ICommandList* commands) {
    const uint32_t total = std::max(grid_.total(), 1u);
    const uint32_t columns = std::min(total, kProbesPerRow);
    const uint32_t rows = (total + kProbesPerRow - 1) / kProbesPerRow;
    const auto make = [&](const char* name, nvrhi::Format format, uint32_t tile_width,
                          uint32_t tile_height, bool is_target) {
        nvrhi::TextureDesc desc;
        desc.width = columns * tile_width;
        desc.height = rows * tile_height;
        desc.format = format;
        desc.debugName = name;
        desc.isRenderTarget = is_target;
        desc.isUAV = !is_target;
        desc.initialState = format == nvrhi::Format::D32 ? nvrhi::ResourceStates::DepthWrite
                                                         : nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        return device_->createTexture(desc);
    };
    constexpr uint32_t kWidth = kFaceSize * 6;
    using nvrhi::Format;
    seen_color_ = make("probe color", Format::RGBA8_UNORM, kWidth, kFaceSize, true);
    seen_normal_ = make("probe normal", Format::RG16_SNORM, kWidth, kFaceSize, true);
    seen_emissive_ = make("probe emissive", Format::R11G11B10_FLOAT, kWidth, kFaceSize, true);
    seen_distance_ = make("probe distance", Format::R32_FLOAT, kWidth, kFaceSize, true);
    seen_depth_ = make("probe depth", Format::D32, kWidth, kFaceSize, true);
    framebuffer_ = device_->createFramebuffer(nvrhi::FramebufferDesc()
                                                  .addColorAttachment(seen_color_)
                                                  .addColorAttachment(seen_normal_)
                                                  .addColorAttachment(seen_emissive_)
                                                  .addColorAttachment(seen_distance_)
                                                  .setDepthAttachment(seen_depth_));
    radiance_ = make("probe radiance", Format::RGBA16_FLOAT, kWidth, kFaceSize, false);
    irradiance_ =
        make("probe light", Format::RGBA16_FLOAT, kIrradianceTile, kIrradianceTile, false);
    distance_ = make("probe view", Format::RGBA16_FLOAT, kDetailTile, kDetailTile, false);
    reflection_ = make("probe reflection", Format::RGBA16_FLOAT, kDetailTile, kDetailTile, false);
    // Zero marks probes that are not ready.
    commands->clearTextureFloat(irradiance_, nvrhi::AllSubresources, nvrhi::Color(0.0f));
}

bool ProbeField::update(nvrhi::ICommandList* commands,
                        const std::optional<RenderScene::ProbeVolume>& volume, std::string shapes,
                        std::string light) {
    const Grid wanted = volume ? make_grid(*volume) : Grid{};
    const bool replaced = !irradiance_ || !(wanted == grid_);
    if (replaced) {
        grid_ = wanted;
        make_textures(commands);
        captured_ = next_capture_ = next_update_ = 0;
        shapes_.clear();
    }
    const uint32_t total = grid_.total();
    if (total == 0) {
        captures_left_ = updates_left_ = 0;
        return replaced;
    }
    if (replaced || shapes != shapes_) captures_left_ = total;
    if (replaced || shapes != shapes_ || light != light_) updates_left_ = total * kBounces;
    shapes_ = std::move(shapes);
    light_ = std::move(light);
    return replaced;
}

uint32_t ProbeField::plan_copies(uint64_t vertices) {
    const uint64_t affordable = kVerticesPerFrame / std::max<uint64_t>(vertices * 6, 1);
    const uint32_t before_end = grid_.total() - next_capture_;
    planned_ = std::min({captures_left_, before_end,
                         static_cast<uint32_t>(std::clamp<uint64_t>(affordable, 1, kMaxProbes))});
    return planned_ * 6;
}

void ProbeField::bind(const Resources& r) {
    using Item = nvrhi::BindingSetItem;
    const auto make_set = [&](const std::vector<Item>& items, nvrhi::IBindingLayout* layout) {
        nvrhi::BindingSetDesc desc;
        for (const Item& item : items) desc.addItem(item);
        return device_->createBindingSet(desc, layout);
    };
    indices_ = r.indices;
    capture_bindings_ = make_set(
        {Item::ConstantBuffer(0, r.frame), Item::PushConstants(1, sizeof(CaptureConstants)),
         Item::StructuredBuffer_SRV(0, r.vertices), Item::StructuredBuffer_SRV(1, r.instances),
         Item::StructuredBuffer_SRV(2, r.materials), Item::Sampler(0, r.material_sampler)},
        capture_layout_);
    relight_bindings_ = make_set(
        {Item::ConstantBuffer(0, r.frame), Item::PushConstants(1, sizeof(uint32_t)),
         Item::StructuredBuffer_SRV(3, r.lights), Item::Texture_SRV(4, r.shadow_maps),
         Item::StructuredBuffer_SRV(5, r.shadow_views), Item::Texture_SRV(8, r.sky_background),
         Item::Texture_SRV(9, r.sky_reflection), Item::Texture_SRV(10, r.sky_diffuse),
         Item::Texture_SRV(11, irradiance_), Item::Texture_SRV(12, distance_),
         Item::Texture_SRV(13, reflection_), Item::Texture_SRV(14, seen_color_),
         Item::Texture_SRV(15, seen_normal_), Item::Texture_SRV(16, seen_emissive_),
         Item::Texture_SRV(17, seen_distance_), Item::Sampler(1, r.shadow_sampler),
         Item::Sampler(2, r.sky_sampler), Item::Texture_UAV(0, radiance_)},
        relight_layout_);
    nvrhi::ITexture* const results[kKindCount] = {irradiance_, reflection_, distance_};
    for (uint32_t kind = 0; kind < kKindCount; ++kind) {
        blend_bindings_[kind] = make_set(
            {Item::ConstantBuffer(0, r.frame), Item::PushConstants(1, sizeof(BlendConstants)),
             Item::Texture_SRV(0, radiance_), Item::Texture_SRV(1, seen_distance_),
             Item::Texture_UAV(0, results[kind])},
            blend_layout_);
    }
}

void ProbeField::blend(nvrhi::ICommandList* commands, uint32_t kind, uint32_t first,
                       uint32_t count) {
    nvrhi::ComputeState state;
    state.pipeline = blend_pipeline_;
    state.bindings = {blend_bindings_[kind]};
    commands->setComputeState(state);
    const BlendConstants constants{first, kind};
    commands->setPushConstants(&constants, sizeof(constants));
    const uint32_t groups = group_count(kind == kIrradiance ? kIrradianceTile : kDetailTile);
    commands->dispatch(groups, groups, count);
}

void ProbeField::render(nvrhi::ICommandList* commands, nvrhi::IDescriptorTable* material_images,
                        nvrhi::IBuffer* draws, uint32_t first_draw, uint32_t draw_count) {
    if (planned_ > 0) {
        const nvrhi::TextureDesc& target = seen_color_->getDesc();
        const float width = static_cast<float>(target.width);
        const float height = static_cast<float>(target.height);
        nvrhi::GraphicsState state;
        state.pipeline = clear_pipeline_;
        state.framebuffer = framebuffer_;
        state.bindings = {capture_bindings_};
        state.viewport.addViewportAndScissorRect(nvrhi::Viewport(width, height));
        const CaptureConstants constants{next_capture_, planned_, {width, height}};
        commands->setGraphicsState(state);
        commands->setPushConstants(&constants, sizeof(constants));
        commands->draw(nvrhi::DrawArguments().setVertexCount(6).setInstanceCount(planned_));
        if (draw_count > 0) {
            state.pipeline = capture_pipeline_;
            state.bindings = {capture_bindings_, material_images};
            state.indexBuffer = {indices_, nvrhi::Format::R32_UINT, 0};
            state.indirectParams = draws;
            commands->setGraphicsState(state);
            commands->setPushConstants(&constants, sizeof(constants));
            commands->drawIndexedIndirect(
                first_draw * static_cast<uint32_t>(sizeof(nvrhi::DrawIndexedIndirectArguments)),
                draw_count);
        }
        blend(commands, kDistance, next_capture_, planned_);
        captured_ = std::max(captured_, next_capture_ + planned_);
        next_capture_ = (next_capture_ + planned_) % grid_.total();
        captures_left_ -= planned_;
    }

    if (updates_left_ == 0 || captured_ == 0) return;
    if (next_update_ >= captured_) next_update_ = 0;
    const uint32_t count = std::min({kUpdatesPerFrame, updates_left_, captured_ - next_update_});
    nvrhi::ComputeState state;
    state.pipeline = relight_pipeline_;
    state.bindings = {relight_bindings_};
    commands->setComputeState(state);
    commands->setPushConstants(&next_update_, sizeof(next_update_));
    commands->dispatch(group_count(kFaceSize * 6), group_count(kFaceSize), count);
    blend(commands, kIrradiance, next_update_, count);
    blend(commands, kReflection, next_update_, count);
    next_update_ += count;
    // Until all probes have pictures, updates only follow along.
    if (captures_left_ == 0) updates_left_ -= count;
}

}  // namespace kiln
