#include "kiln/render/ripples.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace kiln {
namespace {

constexpr double kStep = 1.0 / Fluids::kStepsPerSecond;
// After a longer pause, the rest is left out.
constexpr int kMostSteps = 8;

// Must match ripples_push.comp and ripples_move.comp.
struct PushJob {
    glm::mat4 to_water;  // from the cells of a fluid
    glm::vec2 low;
    float texel;
    float passed;
    float cell;
    uint32_t layer;
};
struct MoveJob {
    glm::ivec2 shift;  // how far the map moved, in texels
    float texel;
    float dt;
    uint32_t layer;
    uint32_t turn;
    uint32_t is_new;
};

nvrhi::BufferHandle make_cells(nvrhi::IDevice* device, const char* name, size_t stride,
                               size_t maps) {
    nvrhi::BufferDesc desc;
    desc.debugName = name;
    desc.structStride = static_cast<uint32_t>(stride);
    desc.byteSize = stride * maps * Ripples::kSize * Ripples::kSize;
    desc.canHaveUAVs = true;
    desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
    desc.keepInitialState = true;
    return create_buffer(device, desc);
}

// Whether the box of a fluid reaches the surface of a water.
bool touches(const RenderScene::FluidPlace& fluid, const RenderScene::WaterPlace& water) {
    const glm::vec3 half = 0.5f * fluid.fluid.size;
    if (std::abs(fluid.center.y - water.place[3].y) > half.y) return false;
    const glm::vec3 middle(glm::inverse(water.place) * glm::vec4(fluid.center, 1.0f));
    const float around = glm::length(glm::vec2(half.x, half.z));
    return std::abs(middle.x) < 0.5f * water.water.width + around &&
           std::abs(middle.z) < 0.5f * water.water.length + around;
}

}  // namespace

Ripples::Ripples(nvrhi::IDevice* device) : device_(device) {
    using Item = nvrhi::BindingLayoutItem;
    using Resource = nvrhi::BindingSetItem;
    push_ = ComputePass(device, shaders::ripples_push_comp(),
                        {Item::PushConstants(0, sizeof(PushJob)), Item::StructuredBuffer_SRV(0),
                         Item::StructuredBuffer_SRV(1), Item::StructuredBuffer_UAV(0)});
    move_ = ComputePass(device, shaders::ripples_move_comp(),
                        {Item::PushConstants(0, sizeof(MoveJob)), Item::StructuredBuffer_UAV(0),
                         Item::StructuredBuffer_UAV(1), Item::Texture_UAV(2)});
    cells_ = make_cells(device, "ripples", sizeof(Cell), size_t{2} * kMaxWaters);
    pushes_ = make_cells(device, "ripple pushes", sizeof(int32_t), kMaxWaters);
    nvrhi::TextureDesc desc;
    desc.dimension = nvrhi::TextureDimension::Texture2DArray;
    desc.width = desc.height = kSize;
    desc.arraySize = kMaxWaters;
    desc.format = nvrhi::Format::RG16_FLOAT;
    desc.isUAV = true;
    desc.debugName = "ripple slopes";
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    slopes_ = create_texture(device, desc);
    move_bindings_ = move_.bind(
        {Resource::PushConstants(0, sizeof(MoveJob)), Resource::StructuredBuffer_UAV(0, cells_),
         Resource::StructuredBuffer_UAV(1, pushes_),
         Resource::Texture_UAV(2, slopes_, nvrhi::Format::UNKNOWN, nvrhi::AllSubresources,
                               nvrhi::TextureDimension::Texture2DArray)});
}

void Ripples::place(const RenderScene& scene) {
    for (size_t i = 0; i < maps_.size(); ++i) {
        Map& map = maps_[i];
        const bool was_on = map.on;
        map.on = i < scene.waters.size() &&
                 std::any_of(scene.fluids.begin(), scene.fluids.end(),
                             [&](const auto& fluid) { return touches(fluid, scene.waters[i]); });
        if (!map.on) continue;
        const auto& [place, water] = scene.waters[i];
        const float width =
            std::clamp(std::max(water.width, water.length) + 1.0f, kLeastWidth, kMostWidth);
        if (!was_on || width != map.width) map.is_new = true;
        map.width = width;
        // It moves in whole texels, so that the ripples do not get softer each time.
        const float texel = width / static_cast<float>(kSize);
        const glm::vec3 eye(glm::inverse(place) * scene.camera_world[3]);
        const auto middle = [&](float camera, float side) {
            const float free = std::max(0.5f * (side + 1.0f - width), 0.0f);
            return std::round(std::clamp(camera, -free, free) / texel) * texel;
        };
        map.low =
            glm::vec2(middle(eye.x, water.width), middle(eye.z, water.length)) - 0.5f * width;
        if (map.is_new) map.past_low = map.low;
    }
}

glm::vec4 Ripples::map(size_t water) const {
    if (water >= maps_.size() || !maps_[water].on) return glm::vec4(0.0f);
    const Map& map = maps_[water];
    return {map.low, 1.0f / map.width, 0.0f};
}

void Ripples::step(nvrhi::ICommandList* commands, const RenderScene& scene, const Fluids& fluids) {
    const bool goes_on = scene.time >= done_ && done_ > 0.0;
    if (!goes_on) {
        done_ = scene.time;
        for (Map& map : maps_) map.is_new = true;
    }
    const int wanted = static_cast<int>((scene.time - done_) / kStep + 0.01);
    done_ += wanted * kStep;
    // Without a step, what is new still has to be empty.
    const bool any_new = std::any_of(maps_.begin(), maps_.end(),
                                     [](const Map& map) { return map.on && map.is_new; });
    const int steps = std::clamp(wanted, any_new ? 1 : 0, kMostSteps);
    if (steps == 0 || std::none_of(maps_.begin(), maps_.end(), [](const Map& m) { return m.on; })) {
        return;
    }
    if (!cleared_) commands->clearBufferUInt(pushes_, 0);
    cleared_ = true;
    using Item = nvrhi::BindingSetItem;
    for (uint32_t i = 0; i < kMaxWaters; ++i) {
        const Map& map = maps_[i];
        if (!map.on || wanted == 0) continue;
        for (const Fluids::Volume& volume : fluids.volumes()) {
            const glm::mat4 to_world =
                glm::scale(glm::translate(glm::mat4(1.0f), volume.corner), glm::vec3(volume.cell));
            const PushJob job{glm::inverse(scene.waters[i].place) * to_world,
                              map.low,
                              map.width / static_cast<float>(kSize),
                              static_cast<float>(wanted * kStep),
                              volume.cell,
                              i};
            const nvrhi::BindingSetHandle bindings =
                push_.bind({Item::PushConstants(0, sizeof(PushJob)),
                            Item::StructuredBuffer_SRV(0, volume.particles[volume.turn]),
                            Item::StructuredBuffer_SRV(1, volume.counts),
                            Item::StructuredBuffer_UAV(0, pushes_)});
            push_.run_indirect(commands, bindings, volume.particle_groups, job);
        }
    }
    for (int step = 0; step < steps; ++step) {
        // See Fluids::step: without this, a pass would not wait for the one before.
        commands->setBufferState(cells_, nvrhi::ResourceStates::UnorderedAccess);
        commands->setBufferState(pushes_, nvrhi::ResourceStates::UnorderedAccess);
        for (uint32_t i = 0; i < kMaxWaters; ++i) {
            Map& map = maps_[i];
            if (!map.on) continue;
            const float texel = map.width / static_cast<float>(kSize);
            const MoveJob job{glm::ivec2(glm::round((map.low - map.past_low) / texel)),
                              texel,
                              static_cast<float>(kStep),
                              i,
                              turn_,
                              map.is_new ? 1u : 0u};
            move_.run_grid(commands, move_bindings_, kSize / 8, kSize / 8, job);
            map.past_low = map.low;
            map.is_new = false;
        }
        turn_ = 1 - turn_;
    }
}

}  // namespace kiln
