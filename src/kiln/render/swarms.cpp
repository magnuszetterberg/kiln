#include "kiln/render/swarms.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace kiln {
namespace {

// Must match swarm.glsl.
constexpr uint32_t kFills = 1;
constexpr uint32_t kAroundCamera = 2;
constexpr uint32_t kOnce = 4;
constexpr uint32_t kLands = 8;
constexpr uint32_t kRound = 16;
constexpr uint32_t kStreaks = 32;
constexpr glm::dvec3 kFlow(0.9, 1.1, 0.7);  // how fast the phases of the turbulence change

float share_of(double value) {
    return static_cast<float>(value - std::floor(value));
}

nvrhi::ShaderHandle make_shader(nvrhi::IDevice* device, const ShaderCode& code,
                                nvrhi::ShaderType type) {
    nvrhi::ShaderDesc desc;
    desc.shaderType = type;
    desc.debugName = code.name;
    return device->createShader(desc, code.words, code.size);
}

}  // namespace

GpuSwarm gpu_swarm(const RenderScene::SwarmPlace& swarm, double time, double passed) {
    const Swarm& s = swarm.swarm;
    GpuSwarm gpu{};
    for (int axis = 0; axis < 3; ++axis) {
        const glm::vec3 direction(swarm.world[axis]);
        gpu.place[axis] = glm::vec4(direction / std::max(glm::length(direction), 1e-6f), 0.0f);
    }
    gpu.place[3] = swarm.world[3];
    const float life = std::max(s.life, 1e-3f);
    // Nothing can be repeated in a box without a size.
    const glm::vec3 box = s.fill ? glm::max(s.box, glm::vec3(0.01f)) : s.box;
    gpu.box = glm::vec4(box, life);
    gpu.start = {s.speed, std::cos(glm::radians(s.spread)), s.drag, s.stretch};
    gpu.pull = glm::vec4(glm::vec3(0.0f, -9.81f * s.gravity, 0.0f) + s.drag * s.wind,
                         swarm.world[3].y + s.ground);
    const glm::vec3 falling = s.wind - glm::vec3(0.0f, s.speed, 0.0f);
    // Only the part of the way since the last whole box counts, which keeps the numbers small.
    glm::vec3 drift(0.0f);
    if (s.fill) {
        for (int axis = 0; axis < 3; ++axis) {
            drift[axis] = box[axis] * share_of(static_cast<double>(falling[axis]) * time /
                                               static_cast<double>(box[axis]));
        }
    }
    gpu.drift = glm::vec4(drift, s.bounce);
    gpu.falling = glm::vec4(falling, glm::radians(s.swirl));
    gpu.color = glm::vec4(s.color * s.brightness, s.size);
    gpu.end_color = glm::vec4(s.end_color * s.brightness, s.size * s.end_size);
    glm::vec3 phases;
    for (int axis = 0; axis < 3; ++axis) {
        phases[axis] =
            glm::two_pi<float>() * share_of(kFlow[axis] * static_cast<double>(s.turbulence_speed) *
                                            time / glm::two_pi<double>());
    }
    gpu.waves = glm::vec4(phases, 1.0f / std::max(s.turbulence_size, 1e-3f));
    const double lives = std::max(time, 0.0) / static_cast<double>(life);
    const double since = s.loop ? time : time - static_cast<double>(s.start);
    gpu.clock = {share_of(lives), static_cast<float>(passed), static_cast<float>(since),
                 s.turbulence};
    uint32_t flags = 0;
    if (s.fill) flags |= kFills;
    if (s.around_camera) flags |= kAroundCamera;
    if (!s.loop) flags |= kOnce;
    if (s.lands) flags |= kLands;
    if (s.round) flags |= kRound;
    if (s.stretch > 0.0f) flags |= kStreaks;
    gpu.what = {static_cast<uint32_t>(static_cast<uint64_t>(lives)), flags,
                static_cast<uint32_t>(s.seed), 0};
    return gpu;
}

Swarms::Swarms(nvrhi::IDevice* device, const Targets& targets) : device_(device) {
    using Item = nvrhi::BindingLayoutItem;
    nvrhi::BindingLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::AllGraphics;
    layout.bindings = {Item::VolatileConstantBuffer(0), Item::PushConstants(1, sizeof(uint32_t)),
                       Item::StructuredBuffer_SRV(0)};
    layout_ = device->createBindingLayout(layout);

    solid_desc_.VS = make_shader(device, shaders::swarm_solid_vert(), nvrhi::ShaderType::Vertex);
    solid_desc_.PS = make_shader(device, shaders::swarm_solid_frag(), nvrhi::ShaderType::Pixel);
    solid_desc_.bindingLayouts = {layout_};
    solid_desc_.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    solid_desc_.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Greater;
    solid_ = device->createGraphicsPipeline(solid_desc_, targets.gbuffer->getFramebufferInfo());

    picture_ = device->createFramebuffer(nvrhi::FramebufferDesc()
                                             .addColorAttachment(targets.picture)
                                             .setDepthAttachment(targets.depth));
    nvrhi::GraphicsPipelineDesc glow = solid_desc_;
    glow.VS = make_shader(device, shaders::swarm_glow_vert(), nvrhi::ShaderType::Vertex);
    glow.PS = make_shader(device, shaders::swarm_glow_frag(), nvrhi::ShaderType::Pixel);
    glow.renderState.depthStencilState.depthWriteEnable = false;
    nvrhi::BlendState::RenderTarget& blend = glow.renderState.blendState.targets[0];
    blend.blendEnable = true;
    blend.srcBlend = nvrhi::BlendFactor::One;
    blend.destBlend = nvrhi::BlendFactor::One;
    glow_ = device->createGraphicsPipeline(glow, picture_->getFramebufferInfo());
}

void Swarms::update(nvrhi::ICommandList* commands, const RenderScene& scene, bool has_past) {
    draws_.clear();
    const double passed = has_past ? scene.time - last_time_ : 0.0;
    last_time_ = scene.time;
    std::vector<GpuSwarm> swarms;
    for (const RenderScene::SwarmPlace& place : scene.swarms) {
        const Swarm& swarm = place.swarm;
        const double since = scene.time - static_cast<double>(swarm.start);
        const bool over = !swarm.loop && !swarm.fill &&
                          (since < 0.0 || since > 1.1 * static_cast<double>(swarm.life));
        if (swarm.count <= 0 || over) continue;
        const uint32_t corners = swarm.stretch > 0.0f ? 6 : 3;
        draws_.push_back({static_cast<uint32_t>(swarms.size()),
                          static_cast<uint32_t>(swarm.count) * corners, swarm.look});
        swarms.push_back(gpu_swarm(place, scene.time, passed));
    }
    if (swarms.empty()) return;
    const size_t bytes = swarms.size() * sizeof(GpuSwarm);
    if (!buffer_ || buffer_->getDesc().byteSize < bytes) {
        nvrhi::BufferDesc desc;
        desc.debugName = "swarms";
        desc.byteSize = 2 * bytes;
        desc.structStride = sizeof(GpuSwarm);
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        buffer_ = create_buffer(device_, desc);
        bindings_ = nullptr;
    }
    commands->writeBuffer(buffer_, swarms.data(), bytes);
}

void Swarms::draw(nvrhi::ICommandList* commands, nvrhi::IGraphicsPipeline* pipeline,
                  nvrhi::IFramebuffer* target, SwarmLook look) {
    nvrhi::GraphicsState state;
    for (const Draw& draw : draws_) {
        if (draw.look != look) continue;
        if (!bindings_) {
            using Item = nvrhi::BindingSetItem;
            nvrhi::BindingSetDesc desc;
            desc.bindings = {Item::ConstantBuffer(0, frame_),
                             Item::PushConstants(1, sizeof(uint32_t)),
                             Item::StructuredBuffer_SRV(0, buffer_)};
            bindings_ = device_->createBindingSet(desc, layout_);
        }
        if (state.pipeline == nullptr) {
            state.pipeline = pipeline;
            state.framebuffer = target;
            state.bindings = {bindings_};
            state.viewport.addViewportAndScissorRect(target->getFramebufferInfo().getViewport());
            commands->setGraphicsState(state);
        }
        commands->setPushConstants(&draw.index, sizeof(draw.index));
        commands->draw(nvrhi::DrawArguments().setVertexCount(draw.vertices));
    }
}

void Swarms::draw_solid(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* gbuffer, bool rich) {
    if (rich && !solid_rich_) {
        nvrhi::GraphicsPipelineDesc desc = solid_desc_;
        desc.PS = make_shader(device_, shaders::swarm_solid_rich_frag(), nvrhi::ShaderType::Pixel);
        solid_rich_ = device_->createGraphicsPipeline(desc, gbuffer->getFramebufferInfo());
    }
    draw(commands, rich ? solid_rich_ : solid_, gbuffer, SwarmLook::kSolid);
}

void Swarms::draw_glow(nvrhi::ICommandList* commands) {
    draw(commands, glow_, picture_, SwarmLook::kGlow);
}

}  // namespace kiln
