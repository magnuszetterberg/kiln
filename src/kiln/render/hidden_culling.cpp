#include "kiln/render/hidden_culling.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

namespace kiln {
namespace {

struct CullConstants {
    uint32_t count;
    uint32_t second_time;
    uint32_t second_draws;
    uint32_t has_pyramid;
};

struct CullCopiesConstants {
    CullConstants common;
    glm::vec4 eye;
};

nvrhi::BufferDesc storage_buffer(const char* name, size_t stride, uint64_t size) {
    nvrhi::BufferDesc desc;
    desc.debugName = name;
    desc.structStride = static_cast<uint32_t>(stride);
    desc.byteSize = size;
    desc.canHaveUAVs = true;
    desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
    desc.keepInitialState = true;
    return desc;
}

}  // namespace

HiddenCulling::HiddenCulling(nvrhi::IDevice* device, nvrhi::ITexture* depth)
    : device_(device), depth_(depth) {
    using Layout = nvrhi::BindingLayoutItem;
    using Item = nvrhi::BindingSetItem;
    shrink_ = ComputePass(device, shaders::pyramid_comp(),
                          {Layout::PushConstants(0, sizeof(glm::uvec2)), Layout::Texture_SRV(0),
                           Layout::Texture_UAV(0)});
    cull_ = ComputePass(
        device, shaders::cull_comp(),
        {Layout::PushConstants(1, sizeof(CullConstants)), Layout::VolatileConstantBuffer(0),
         Layout::Texture_SRV(0), Layout::StructuredBuffer_SRV(1), Layout::StructuredBuffer_UAV(0),
         Layout::StructuredBuffer_UAV(1), Layout::StructuredBuffer_UAV(2),
         Layout::StructuredBuffer_UAV(3)});
    cull_copies_ = ComputePass(
        device, shaders::cull_copies_comp(),
        {Layout::PushConstants(1, sizeof(CullCopiesConstants)), Layout::VolatileConstantBuffer(0),
         Layout::Texture_SRV(0), Layout::StructuredBuffer_SRV(1), Layout::StructuredBuffer_SRV(2),
         Layout::StructuredBuffer_SRV(40), Layout::StructuredBuffer_SRV(41),
         Layout::StructuredBuffer_UAV(0), Layout::StructuredBuffer_UAV(1),
         Layout::StructuredBuffer_UAV(2), Layout::StructuredBuffer_UAV(3)});
    if (!ready()) return;

    // With sizes that are powers of two, every texel stands for exactly four of the level below.
    const nvrhi::TextureDesc& picture = depth->getDesc();
    const uint32_t width = std::bit_ceil((picture.width + 1) / 2);
    const uint32_t height = std::bit_ceil((picture.height + 1) / 2);
    const uint32_t level_count = static_cast<uint32_t>(std::bit_width(std::max(width, height)));
    pyramid_ = make_storage_texture(device, "depth pyramid", nvrhi::Format::R32_FLOAT, width,
                                    height, level_count);
    for (uint32_t level = 0; level < level_count; ++level) {
        const Item source =
            level == 0 ? Item::Texture_SRV(0, depth)
                       : Item::Texture_SRV(0, pyramid_, nvrhi::Format::UNKNOWN,
                                           nvrhi::TextureSubresourceSet(level - 1, 1, 0, 1));
        levels_.push_back(
            shrink_.bind({Item::PushConstants(0, sizeof(glm::uvec2)), source,
                          Item::Texture_UAV(0, pyramid_, nvrhi::Format::UNKNOWN,
                                            nvrhi::TextureSubresourceSet(level, 1, 0, 1))}));
    }

    nvrhi::BufferDesc view;
    view.debugName = "culling view";
    view.byteSize = sizeof(View);
    view.isConstantBuffer = true;
    view.isVolatile = true;
    view.maxVersions = 16;
    view_buffer_ = create_buffer(device, view);
    counts_ = create_buffer(device,
                            storage_buffer("shown counts", sizeof(uint32_t), 2 * sizeof(uint32_t)));
}

void HiddenCulling::begin(nvrhi::ICommandList* commands, const std::vector<Candidate>& candidates,
                          CopyWork copies, uint32_t second_draws, nvrhi::IBuffer* draws,
                          nvrhi::IBuffer* visible) {
    nvrhi::BufferHandle& counter = read_counts_[frame_ % read_counts_.size()];
    if (counter) {
        if (const void* mapped = device_->mapBuffer(counter, nvrhi::CpuAccessMode::Read)) {
            std::memcpy(&shown_, mapped, sizeof(shown_));
            device_->unmapBuffer(counter);
        }
    }
    count_ = static_cast<uint32_t>(candidates.size());
    second_draws_ = second_draws;
    draws_ = draws;
    visible_ = visible;
    if (!candidates_ || candidates_->getDesc().byteSize < candidates.size() * sizeof(Candidate)) {
        const uint64_t room = candidates.size() + candidates.size() / 2 + 1;
        nvrhi::BufferDesc desc =
            storage_buffer("candidates", sizeof(Candidate), room * sizeof(Candidate));
        desc.canHaveUAVs = false;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        candidates_ = create_buffer(device_, desc);
        waiting_ = create_buffer(
            device_, storage_buffer("waiting", sizeof(uint32_t), room * sizeof(uint32_t)));
    }
    if (count_ > 0) {
        commands->writeBuffer(candidates_, candidates.data(),
                              candidates.size() * sizeof(Candidate));
    }
    copies_ = std::move(copies);
    const std::vector<CopyStore::Work>& works = copies_.works;
    if (!works_ || works_->getDesc().byteSize < works.size() * sizeof(CopyStore::Work)) {
        const uint64_t room = works.size() + works.size() / 2 + 1;
        nvrhi::BufferDesc desc = storage_buffer("groups of copies", sizeof(CopyStore::Work),
                                                room * sizeof(CopyStore::Work));
        desc.canHaveUAVs = false;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        works_ = create_buffer(device_, desc);
        waiting_copies_ = create_buffer(device_, storage_buffer("waiting copies", sizeof(uint32_t),
                                                                room * 2 * sizeof(uint32_t)));
    }
    const std::vector<Seer>& seers = copies_.seers;
    if (!seers_ || seers_->getDesc().byteSize < seers.size() * sizeof(Seer)) {
        nvrhi::BufferDesc desc =
            storage_buffer("culling views", sizeof(Seer), (seers.size() * 2 + 16) * sizeof(Seer));
        desc.canHaveUAVs = false;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        seers_ = create_buffer(device_, desc);
    }
    if (!works.empty()) {
        commands->writeBuffer(works_, works.data(), works.size() * sizeof(CopyStore::Work));
        commands->writeBuffer(seers_, seers.data(), seers.size() * sizeof(Seer));
    }
    commands->clearBufferUInt(counts_, 0);
}

void HiddenCulling::cull(nvrhi::ICommandList* commands, const View& view, bool second_time,
                         bool has_pyramid) {
    commands->writeBuffer(view_buffer_, &view, sizeof(view));
    using Item = nvrhi::BindingSetItem;
    const auto constants = [&](uint32_t count) {
        return CullConstants{count, second_time ? 1u : 0u, second_draws_, has_pyramid ? 1u : 0u};
    };
    const uint32_t work_count =
        static_cast<uint32_t>(second_time ? copies_.of_camera : copies_.works.size());
    if (work_count > 0) {
        const nvrhi::BindingSetHandle bindings = cull_copies_.bind(
            {Item::PushConstants(1, sizeof(CullCopiesConstants)),
             Item::ConstantBuffer(0, view_buffer_), Item::Texture_SRV(0, pyramid_),
             Item::StructuredBuffer_SRV(1, works_), Item::StructuredBuffer_SRV(2, seers_),
             Item::StructuredBuffer_SRV(40, copies_.store->copies()),
             Item::StructuredBuffer_SRV(41, copies_.store->fields()),
             Item::StructuredBuffer_UAV(0, draws_), Item::StructuredBuffer_UAV(1, visible_),
             Item::StructuredBuffer_UAV(2, waiting_copies_),
             Item::StructuredBuffer_UAV(3, counts_)});
        cull_copies_.run_groups(
            commands, bindings, work_count,
            CullCopiesConstants{constants(work_count), glm::vec4(copies_.eye, 0.0f)});
    }
    if (count_ == 0) return;
    const nvrhi::BindingSetHandle bindings = cull_.bind(
        {Item::PushConstants(1, sizeof(CullConstants)), Item::ConstantBuffer(0, view_buffer_),
         Item::Texture_SRV(0, pyramid_), Item::StructuredBuffer_SRV(1, candidates_),
         Item::StructuredBuffer_UAV(0, draws_), Item::StructuredBuffer_UAV(1, visible_),
         Item::StructuredBuffer_UAV(2, waiting_), Item::StructuredBuffer_UAV(3, counts_)});
    cull_.run_groups(commands, bindings, (count_ + 63) / 64, constants(count_));
}

void HiddenCulling::find_first(nvrhi::ICommandList* commands) {
    cull(commands, last_view_.value_or(View{}), false, last_view_.has_value());
}

void HiddenCulling::find_rest(nvrhi::ICommandList* commands, const View& view) {
    View complete = view;
    complete.size.z = static_cast<float>(levels_.size());
    const nvrhi::TextureDesc& picture = depth_->getDesc();
    const nvrhi::TextureDesc& top = pyramid_->getDesc();
    glm::uvec2 source(picture.width, picture.height);
    for (size_t level = 0; level < levels_.size(); ++level) {
        const uint32_t width = std::max(top.width >> level, 1u);
        const uint32_t height = std::max(top.height >> level, 1u);
        shrink_.run(commands, levels_[level], width, height, 1, source);
        source = {width, height};
    }
    cull(commands, complete, true, true);
    last_view_ = complete;

    nvrhi::BufferHandle& counter = read_counts_[frame_ % read_counts_.size()];
    if (!counter) {
        nvrhi::BufferDesc desc;
        desc.debugName = "shown counts for the CPU";
        desc.byteSize = sizeof(Shown);
        desc.cpuAccess = nvrhi::CpuAccessMode::Read;
        desc.initialState = nvrhi::ResourceStates::CopyDest;
        desc.keepInitialState = true;
        counter = create_buffer(device_, desc);
    }
    commands->copyBuffer(counter, 0, counts_, 0, sizeof(Shown));
    ++frame_;
}

}  // namespace kiln
