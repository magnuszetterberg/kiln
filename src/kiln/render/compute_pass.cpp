#include "kiln/render/compute_pass.h"

namespace kiln {
namespace {

nvrhi::BindingLayoutHandle make_layout(nvrhi::IDevice* device,
                                       const std::vector<nvrhi::BindingLayoutItem>& items) {
    nvrhi::BindingLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::Compute;
    layout.bindings = items;
    return device->createBindingLayout(layout);
}

}  // namespace

ComputePass::ComputePass(nvrhi::IDevice* device, const ShaderCode& code,
                         const std::vector<nvrhi::BindingLayoutItem>& items)
    : ComputePass(device, code, make_layout(device, items)) {}

ComputePass::ComputePass(nvrhi::IDevice* device, const ShaderCode& code,
                         nvrhi::BindingLayoutHandle layout)
    : device_(device), layout_(std::move(layout)) {
    nvrhi::ShaderDesc shader;
    shader.shaderType = nvrhi::ShaderType::Compute;
    shader.debugName = code.name;
    nvrhi::ComputePipelineDesc pipeline;
    pipeline.CS = device->createShader(shader, code.words, code.size);
    pipeline.bindingLayouts = {layout_};
    pipeline_ = device->createComputePipeline(pipeline);
}

nvrhi::BindingSetHandle ComputePass::bind(const std::vector<nvrhi::BindingSetItem>& items) const {
    nvrhi::BindingSetDesc desc;
    for (const nvrhi::BindingSetItem& item : items) desc.addItem(item);
    return device_->createBindingSet(desc, layout_);
}

void ComputePass::run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings, uint32_t width,
                      uint32_t height, uint32_t layers) const {
    prepare(commands, bindings, nullptr, 0);
    dispatch(commands, width, height, layers);
}

void ComputePass::run_indirect(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings,
                               nvrhi::IBuffer* groups, const void* constants, size_t size) const {
    nvrhi::ComputeState state;
    state.pipeline = pipeline_;
    state.bindings = {bindings};
    state.indirectParams = groups;
    commands->setComputeState(state);
    if (size > 0) commands->setPushConstants(constants, size);
    commands->dispatchIndirect(0);
}

void ComputePass::prepare(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings,
                          const void* constants, size_t size) const {
    nvrhi::ComputeState state;
    state.pipeline = pipeline_;
    state.bindings = {bindings};
    commands->setComputeState(state);
    if (size > 0) commands->setPushConstants(constants, size);
}

void ComputePass::dispatch(nvrhi::ICommandList* commands, uint32_t width, uint32_t height,
                           uint32_t layers) {
    constexpr uint32_t kGroupSize = 8;
    commands->dispatch((width + kGroupSize - 1) / kGroupSize,
                       (height + kGroupSize - 1) / kGroupSize, layers);
}

nvrhi::TextureHandle make_storage_texture(nvrhi::IDevice* device, const char* name,
                                          nvrhi::Format format, uint32_t width, uint32_t height,
                                          uint32_t levels) {
    nvrhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.mipLevels = levels;
    desc.format = format;
    desc.isUAV = true;
    desc.debugName = name;
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    return create_texture(device, desc);
}

}  // namespace kiln
