// These settings must match NVRHI's, because both share the dispatcher defined here.
#define VK_NO_PROTOTYPES
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include "kiln/render/vulkan_dispatcher.h"

#include <vulkan/vulkan.hpp>

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace kiln {

void init_vulkan_dispatcher(PFN_vkGetInstanceProcAddr get_instance_proc, VkInstance instance,
                            VkDevice device) {
    const auto get_device_proc = reinterpret_cast<PFN_vkGetDeviceProcAddr>(
        get_instance_proc(instance, "vkGetDeviceProcAddr"));
    VULKAN_HPP_DEFAULT_DISPATCHER.init(instance, get_instance_proc, device, get_device_proc);
}

}  // namespace kiln
