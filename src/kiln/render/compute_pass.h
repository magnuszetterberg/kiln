#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "kiln/render/gpu_device.h"
#include "kiln/render/shaders.h"

namespace kiln {

// A compute shader that works on images in groups of 8x8.
class ComputePass {
public:
    ComputePass() = default;
    ComputePass(nvrhi::IDevice* device, const ShaderCode& code,
                const std::vector<nvrhi::BindingLayoutItem>& items);

    nvrhi::BindingSetHandle bind(const std::vector<nvrhi::BindingSetItem>& items) const;
    // Covers an area of this size, once for each layer.
    void run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings, uint32_t width,
             uint32_t height, uint32_t layers = 1) const;
    template <typename T>
    void run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings, uint32_t width,
             uint32_t height, uint32_t layers, const T& constants) const {
        prepare(commands, bindings, &constants, sizeof(T));
        dispatch(commands, width, height, layers);
    }
    // For shaders that work on lists. The shader decides how much is in a group. The number of a
    // group is Y * kGroupsInRow + X.
    static constexpr uint32_t kGroupsInRow = 32768;
    template <typename T>
    void run_groups(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings, uint32_t groups,
                    const T& constants) const {
        prepare(commands, bindings, &constants, sizeof(T));
        // More than fit in one row continue in the next one.
        commands->dispatch(std::min(groups, kGroupsInRow),
                           (groups + kGroupsInRow - 1) / kGroupsInRow);
    }
    // The same for shaders that work on whole lines, in all layers.
    template <typename T>
    void run_grid(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings, uint32_t lines,
                  uint32_t layers, const T& constants) const {
        prepare(commands, bindings, &constants, sizeof(T));
        commands->dispatch(lines, layers);
    }
    // Another shader has written how many groups there are.
    void run_indirect(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings,
                      nvrhi::IBuffer* groups) const;
    bool ready() const { return pipeline_ != nullptr; }

private:
    void prepare(nvrhi::ICommandList* commands, nvrhi::IBindingSet* bindings, const void* constants,
                 size_t size) const;
    static void dispatch(nvrhi::ICommandList* commands, uint32_t width, uint32_t height,
                         uint32_t layers);

    nvrhi::IDevice* device_ = nullptr;
    nvrhi::BindingLayoutHandle layout_;
    nvrhi::ComputePipelineHandle pipeline_;
};

// A texture that compute shaders can write to.
nvrhi::TextureHandle make_storage_texture(nvrhi::IDevice* device, const char* name,
                                          nvrhi::Format format, uint32_t width, uint32_t height,
                                          uint32_t levels = 1);

}  // namespace kiln
