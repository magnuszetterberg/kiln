#pragma once

#include <vulkan/vulkan.h>

namespace kiln {

// Loads the Vulkan functions NVRHI calls. Must run before creating an NVRHI device.
// The function table is global, so only one device may be alive at a time.
void init_vulkan_dispatcher(PFN_vkGetInstanceProcAddr get_instance_proc, VkInstance instance,
                            VkDevice device);

}  // namespace kiln
