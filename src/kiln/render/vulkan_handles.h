#pragma once

#include <nvrhi/vulkan.h>
#include <vulkan/vulkan.h>

#include <cstdint>

namespace kiln {

// The Vulkan objects behind a GpuDevice, for code that NVRHI does not cover.
struct VulkanHandles {
    PFN_vkGetInstanceProcAddr get_instance_proc = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
    // The device without NVRHI's validation layer.
    nvrhi::vulkan::IDevice* rhi = nullptr;
};

}  // namespace kiln
