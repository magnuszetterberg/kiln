#define VK_NO_PROTOTYPES
#include "kiln/render/gpu_device.h"

#include <nvrhi/validation.h>
#include <nvrhi/vulkan.h>
#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

#include "kiln/platform/dynamic_library.h"
#include "kiln/render/vulkan_dispatcher.h"
#include "kiln/render/vulkan_handles.h"

namespace kiln {
namespace {

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

template <typename Struct>
struct Feature {
    VkBool32 Struct::*member;
    const char* name;
};

constexpr Feature<VkPhysicalDeviceFeatures> kFeatures10[] = {
    {&VkPhysicalDeviceFeatures::samplerAnisotropy, "samplerAnisotropy"},
    {&VkPhysicalDeviceFeatures::textureCompressionBC, "textureCompressionBC"},
    {&VkPhysicalDeviceFeatures::independentBlend, "independentBlend"},
    {&VkPhysicalDeviceFeatures::fragmentStoresAndAtomics, "fragmentStoresAndAtomics"},
    {&VkPhysicalDeviceFeatures::imageCubeArray, "imageCubeArray"},
    {&VkPhysicalDeviceFeatures::shaderClipDistance, "shaderClipDistance"},
    {&VkPhysicalDeviceFeatures::multiDrawIndirect, "multiDrawIndirect"},
    {&VkPhysicalDeviceFeatures::drawIndirectFirstInstance, "drawIndirectFirstInstance"},
};

constexpr Feature<VkPhysicalDeviceVulkan11Features> kFeatures11[] = {
    {&VkPhysicalDeviceVulkan11Features::shaderDrawParameters, "shaderDrawParameters"},
};

using Vulkan12 = VkPhysicalDeviceVulkan12Features;
constexpr Feature<Vulkan12> kFeatures12[] = {
    {&Vulkan12::timelineSemaphore, "timelineSemaphore"},
    {&Vulkan12::bufferDeviceAddress, "bufferDeviceAddress"},
    {&Vulkan12::descriptorIndexing, "descriptorIndexing"},
    {&Vulkan12::runtimeDescriptorArray, "runtimeDescriptorArray"},
    {&Vulkan12::descriptorBindingPartiallyBound, "descriptorBindingPartiallyBound"},
    {&Vulkan12::descriptorBindingUpdateUnusedWhilePending,
     "descriptorBindingUpdateUnusedWhilePending"},
    {&Vulkan12::descriptorBindingVariableDescriptorCount,
     "descriptorBindingVariableDescriptorCount"},
    {&Vulkan12::descriptorBindingSampledImageUpdateAfterBind,
     "descriptorBindingSampledImageUpdateAfterBind"},
    {&Vulkan12::descriptorBindingStorageImageUpdateAfterBind,
     "descriptorBindingStorageImageUpdateAfterBind"},
    {&Vulkan12::descriptorBindingStorageBufferUpdateAfterBind,
     "descriptorBindingStorageBufferUpdateAfterBind"},
    {&Vulkan12::descriptorBindingUniformTexelBufferUpdateAfterBind,
     "descriptorBindingUniformTexelBufferUpdateAfterBind"},
    {&Vulkan12::descriptorBindingStorageTexelBufferUpdateAfterBind,
     "descriptorBindingStorageTexelBufferUpdateAfterBind"},
    {&Vulkan12::shaderSampledImageArrayNonUniformIndexing,
     "shaderSampledImageArrayNonUniformIndexing"},
    {&Vulkan12::shaderStorageBufferArrayNonUniformIndexing,
     "shaderStorageBufferArrayNonUniformIndexing"},
};

constexpr Feature<VkPhysicalDeviceVulkan13Features> kFeatures13[] = {
    {&VkPhysicalDeviceVulkan13Features::dynamicRendering, "dynamicRendering"},
    {&VkPhysicalDeviceVulkan13Features::synchronization2, "synchronization2"},
    {&VkPhysicalDeviceVulkan13Features::maintenance4, "maintenance4"},
    // What newer shader compilers turn `discard` into.
    {&VkPhysicalDeviceVulkan13Features::shaderDemoteToHelperInvocation,
     "shaderDemoteToHelperInvocation"},
};

// Turns on every listed feature. Returns the name of the first unsupported one, or nullptr.
template <typename Struct, size_t N>
const char* enable_features(const Feature<Struct> (&features)[N], const Struct& supported,
                            Struct& enabled) {
    for (const Feature<Struct>& feature : features) {
        if (supported.*feature.member != VK_TRUE) return feature.name;
        enabled.*feature.member = VK_TRUE;
    }
    return nullptr;
}

// The feature structs of one device, linked for use as a pNext chain.
struct FeatureChain {
    VkPhysicalDeviceFeatures2 core{};
    VkPhysicalDeviceVulkan11Features v11{};
    VkPhysicalDeviceVulkan12Features v12{};
    VkPhysicalDeviceVulkan13Features v13{};
    VkPhysicalDeviceMeshShaderFeaturesEXT mesh{};

    explicit FeatureChain(bool with_mesh) {
        core.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        v11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
        v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        mesh.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT;
        core.pNext = &v11;
        v11.pNext = &v12;
        v12.pNext = &v13;
        v13.pNext = with_mesh ? &mesh : nullptr;
    }
    FeatureChain(const FeatureChain&) = delete;
    FeatureChain& operator=(const FeatureChain&) = delete;
};

int device_rank(VkPhysicalDeviceType type) {
    switch (type) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
            return 4;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
            return 3;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
            return 2;
        case VK_PHYSICAL_DEVICE_TYPE_CPU:
            return 1;
        default:
            return 0;
    }
}

class MessageLog final : public nvrhi::IMessageCallback {
public:
    void message(nvrhi::MessageSeverity severity, const char* text) override {
        if (severity != nvrhi::MessageSeverity::Info) add(text);
    }
    void add(const char* text) {
        std::lock_guard lock(mutex_);
        messages_.emplace_back(text);
    }
    // MoltenVK compares all layouts with a limit that is not for arrays that can change while they
    // are used, for which it allows a million images. The one of TextureStore works in full.
    void set_molten_vk() { molten_vk_ = true; }
    bool is_wrong(const char* text) const {
        return molten_vk_ && std::string_view(text).find("vkGetDescriptorSetLayoutSupport") !=
                                 std::string_view::npos;
    }
    std::vector<std::string> copy() const {
        std::lock_guard lock(mutex_);
        return messages_;
    }

private:
    mutable std::mutex mutex_;
    std::vector<std::string> messages_;
    bool molten_vk_ = false;
};

VKAPI_ATTR VkBool32 VKAPI_CALL on_vulkan_message(VkDebugUtilsMessageSeverityFlagBitsEXT,
                                                 VkDebugUtilsMessageTypeFlagsEXT,
                                                 const VkDebugUtilsMessengerCallbackDataEXT* data,
                                                 void* user) {
    auto* log = static_cast<MessageLog*>(user);
    if (!log->is_wrong(data->pMessage)) log->add(data->pMessage);
    return VK_FALSE;
}

Error vulkan_error(const char* call, VkResult result) {
    return Error{std::string(call) + " failed with VkResult " + std::to_string(result),
                 "run `vulkaninfo --summary` to check the Vulkan driver"};
}

}  // namespace

struct GpuDevice::Impl {
    explicit Impl(DynamicLibrary loaded) : library(std::move(loaded)) {}
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    ~Impl() {
        if (rhi) rhi->waitForIdle();
        rhi = nullptr;
        vulkan_rhi = nullptr;
        if (device != VK_NULL_HANDLE) {
            device_proc<PFN_vkDestroyDevice>("vkDestroyDevice")(device, nullptr);
        }
        if (messenger != VK_NULL_HANDLE) {
            proc<PFN_vkDestroyDebugUtilsMessengerEXT>("vkDestroyDebugUtilsMessengerEXT")(
                instance, messenger, nullptr);
        }
        if (instance != VK_NULL_HANDLE) {
            proc<PFN_vkDestroyInstance>("vkDestroyInstance")(instance, nullptr);
        }
    }

    template <typename Function>
    Function proc(const char* name) const {
        return reinterpret_cast<Function>(get_instance_proc(instance, name));
    }
    template <typename Function>
    Function device_proc(const char* name) const {
        const auto get = proc<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");
        return reinterpret_cast<Function>(get(device, name));
    }

    std::optional<Error> create_instance(const GpuDeviceOptions& options);
    std::optional<Error> pick_physical_device(const std::string& wanted);
    std::optional<Error> create_device(const GpuDeviceOptions& options);
    bool has_instance_extension(const char* name) const;
    bool has_extension(const char* name) const;

    // Declared first so it is destroyed last: everything below calls into it.
    DynamicLibrary library;
    MessageLog log;
    PFN_vkGetInstanceProcAddr get_instance_proc = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue vulkan_queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
    nvrhi::vulkan::DeviceHandle vulkan_rhi;
    nvrhi::DeviceHandle rhi;  // vulkan_rhi, or a validation layer around it
    GpuInfo info;
    bool knows_memory = false;

    VkPhysicalDeviceMemoryBudgetPropertiesEXT memory_budget(
        VkPhysicalDeviceMemoryProperties& properties) {
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{};
        budget.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
        VkPhysicalDeviceMemoryProperties2 memory{};
        memory.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
        memory.pNext = &budget;
        proc<PFN_vkGetPhysicalDeviceMemoryProperties2>("vkGetPhysicalDeviceMemoryProperties2")(
            physical, &memory);
        properties = memory.memoryProperties;
        budget.pNext = nullptr;
        return budget;
    }
};

std::optional<Error> GpuDevice::Impl::create_instance(const GpuDeviceOptions& options) {
    const bool validation = options.validation;
    get_instance_proc =
        reinterpret_cast<PFN_vkGetInstanceProcAddr>(library.symbol("vkGetInstanceProcAddr"));
    if (get_instance_proc == nullptr) {
        return Error{"the Vulkan loader has no vkGetInstanceProcAddr",
                     "reinstall the Vulkan loader"};
    }

    if (validation) {
        const auto enumerate =
            proc<PFN_vkEnumerateInstanceLayerProperties>("vkEnumerateInstanceLayerProperties");
        uint32_t count = 0;
        enumerate(&count, nullptr);
        std::vector<VkLayerProperties> layers(count);
        enumerate(&count, layers.data());
        bool found = false;
        for (const VkLayerProperties& layer : layers) {
            found = found || std::string_view(layer.layerName) == kValidationLayer;
        }
        if (!found) {
            return Error{std::string("Vulkan layer ") + kValidationLayer + " is not installed",
                         "install the Vulkan validation layers, or turn validation off"};
        }
    }

    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pEngineName = "kiln";
    app.apiVersion = VK_API_VERSION_1_3;

    VkDebugUtilsMessengerCreateInfoEXT debug{};
    debug.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    debug.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
    debug.pfnUserCallback = on_vulkan_message;
    debug.pUserData = &log;

    std::vector<const char*> extensions;
    for (const std::string& name : options.window_extensions) extensions.push_back(name.c_str());
    if (validation) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    VkInstanceCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    // Without this, the loader hides drivers that translate to another interface, as on macOS.
    if (has_instance_extension(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        create.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    create.pApplicationInfo = &app;
    if (validation) {
        create.pNext = &debug;
        create.enabledLayerCount = 1;
        create.ppEnabledLayerNames = &kValidationLayer;
    }
    create.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    create.ppEnabledExtensionNames = extensions.data();
    VkResult result = proc<PFN_vkCreateInstance>("vkCreateInstance")(&create, nullptr, &instance);
    if (result != VK_SUCCESS) return vulkan_error("vkCreateInstance", result);

    if (validation) {
        result = proc<PFN_vkCreateDebugUtilsMessengerEXT>("vkCreateDebugUtilsMessengerEXT")(
            instance, &debug, nullptr, &messenger);
        if (result != VK_SUCCESS) return vulkan_error("vkCreateDebugUtilsMessengerEXT", result);
    }
    return std::nullopt;
}

std::optional<Error> GpuDevice::Impl::pick_physical_device(const std::string& wanted) {
    const auto enumerate = proc<PFN_vkEnumeratePhysicalDevices>("vkEnumeratePhysicalDevices");
    const auto get_properties =
        proc<PFN_vkGetPhysicalDeviceProperties>("vkGetPhysicalDeviceProperties");
    uint32_t count = 0;
    enumerate(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    enumerate(instance, &count, devices.data());

    int best = -1;
    std::string names;
    for (VkPhysicalDevice candidate : devices) {
        VkPhysicalDeviceProperties properties{};
        get_properties(candidate, &properties);
        const std::string name = properties.deviceName;
        names += (names.empty() ? "" : ", ") + name;
        if (properties.apiVersion < VK_API_VERSION_1_3) continue;
        if (name.find(wanted) == std::string::npos) continue;
        const int rank = device_rank(properties.deviceType);
        if (rank <= best) continue;
        best = rank;
        physical = candidate;
        info.name = name;
        info.software = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
    }
    if (physical != VK_NULL_HANDLE) {
        VkPhysicalDeviceVulkan12Properties driver{};
        driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES;
        VkPhysicalDeviceProperties2 properties{};
        properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        properties.pNext = &driver;
        proc<PFN_vkGetPhysicalDeviceProperties2>("vkGetPhysicalDeviceProperties2")(physical,
                                                                                   &properties);
        if (driver.driverID == VK_DRIVER_ID_MOLTENVK) log.set_molten_vk();
        return std::nullopt;
    }
    if (devices.empty()) {
        return Error{"no Vulkan device found",
                     "install a GPU driver, or Mesa's software driver (mesa-vulkan-drivers)"};
    }
    return Error{wanted.empty() ? "no device supports Vulkan 1.3"
                                : "no Vulkan 1.3 device matches \"" + wanted + "\"",
                 "available devices: " + names};
}

bool GpuDevice::Impl::has_instance_extension(const char* name) const {
    const auto enumerate =
        proc<PFN_vkEnumerateInstanceExtensionProperties>("vkEnumerateInstanceExtensionProperties");
    uint32_t count = 0;
    enumerate(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    enumerate(nullptr, &count, extensions.data());
    for (const VkExtensionProperties& extension : extensions) {
        if (std::string_view(extension.extensionName) == name) return true;
    }
    return false;
}

bool GpuDevice::Impl::has_extension(const char* name) const {
    const auto enumerate =
        proc<PFN_vkEnumerateDeviceExtensionProperties>("vkEnumerateDeviceExtensionProperties");
    uint32_t count = 0;
    enumerate(physical, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    enumerate(physical, nullptr, &count, extensions.data());
    for (const VkExtensionProperties& extension : extensions) {
        if (std::string_view(extension.extensionName) == name) return true;
    }
    return false;
}

std::optional<Error> GpuDevice::Impl::create_device(const GpuDeviceOptions& options) {
    const auto get_families = proc<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
        "vkGetPhysicalDeviceQueueFamilyProperties");
    uint32_t count = 0;
    get_families(physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    get_families(physical, &count, families.data());
    constexpr VkQueueFlags kNeeded = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
    uint32_t family = 0;
    while (family < count && (families[family].queueFlags & kNeeded) != kNeeded) ++family;
    if (family == count) {
        return Error{info.name + " has no queue for both graphics and compute",
                     "choose another device"};
    }

    const bool mesh_extension = has_extension(VK_EXT_MESH_SHADER_EXTENSION_NAME);
    FeatureChain supported(mesh_extension);
    proc<PFN_vkGetPhysicalDeviceFeatures2>("vkGetPhysicalDeviceFeatures2")(physical,
                                                                           &supported.core);
    info.mesh_shaders = mesh_extension && supported.mesh.meshShader == VK_TRUE &&
                        supported.mesh.taskShader == VK_TRUE;

    FeatureChain enabled(info.mesh_shaders);
    enabled.mesh.meshShader = VK_TRUE;
    enabled.mesh.taskShader = VK_TRUE;
    info.wireframe = supported.core.features.fillModeNonSolid == VK_TRUE;
    enabled.core.features.fillModeNonSolid = supported.core.features.fillModeNonSolid;
    const char* missing =
        enable_features(kFeatures10, supported.core.features, enabled.core.features);
    if (missing == nullptr) missing = enable_features(kFeatures11, supported.v11, enabled.v11);
    if (missing == nullptr) missing = enable_features(kFeatures12, supported.v12, enabled.v12);
    if (missing == nullptr) missing = enable_features(kFeatures13, supported.v13, enabled.v13);
    if (missing != nullptr) {
        return Error{info.name + " lacks the required Vulkan feature " + missing,
                     "update the GPU driver, or choose another device"};
    }

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue{};
    queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue.queueFamilyIndex = family;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;

    std::vector<const char*> extensions;
    if (info.mesh_shaders) extensions.push_back(VK_EXT_MESH_SHADER_EXTENSION_NAME);
    knows_memory = has_extension(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    if (knows_memory) extensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    if (!options.window_extensions.empty()) {
        if (!has_extension(VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
            return Error{info.name + " cannot draw into a window", "choose another device"};
        }
        extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }

    VkDeviceCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    create.pNext = &enabled.core;
    create.queueCreateInfoCount = 1;
    create.pQueueCreateInfos = &queue;
    create.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    create.ppEnabledExtensionNames = extensions.data();
    const VkResult result =
        proc<PFN_vkCreateDevice>("vkCreateDevice")(physical, &create, nullptr, &device);
    if (result != VK_SUCCESS) return vulkan_error("vkCreateDevice", result);

    nvrhi::vulkan::DeviceDesc desc{};
    desc.errorCB = &log;
    desc.instance = instance;
    desc.physicalDevice = physical;
    desc.device = device;
    device_proc<PFN_vkGetDeviceQueue>("vkGetDeviceQueue")(device, family, 0, &desc.graphicsQueue);
    desc.graphicsQueueIndex = static_cast<int>(family);
    desc.deviceExtensions = extensions.data();
    desc.numDeviceExtensions = extensions.size();
    desc.bufferDeviceAddressSupported = true;
    init_vulkan_dispatcher(get_instance_proc, instance, device);
    vulkan_queue = desc.graphicsQueue;
    queue_family = family;
    vulkan_rhi = nvrhi::vulkan::createDevice(desc);
    rhi = vulkan_rhi;
    if (rhi && options.validation) rhi = nvrhi::validation::createValidationLayer(rhi);
    if (!rhi) return Error{"NVRHI could not create a device on " + info.name, "update the driver"};
    return std::nullopt;
}

GpuDevice::GpuDevice(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
GpuDevice::~GpuDevice() = default;

Result<std::unique_ptr<GpuDevice>> GpuDevice::create(const GpuDeviceOptions& options) {
    Result<DynamicLibrary> library = open_vulkan();
    if (!library.ok()) return library.error();
    auto impl = std::make_unique<Impl>(std::move(library.value()));
    if (auto error = impl->create_instance(options)) return *error;
    if (auto error = impl->pick_physical_device(options.device_name)) return *error;
    if (auto error = impl->create_device(options)) return *error;
    return std::unique_ptr<GpuDevice>(new GpuDevice(std::move(impl)));
}

nvrhi::IDevice* GpuDevice::rhi() const {
    return impl_->rhi;
}

const GpuInfo& GpuDevice::info() const {
    return impl_->info;
}

VulkanHandles GpuDevice::vulkan() const {
    return {impl_->get_instance_proc, impl_->instance,     impl_->physical,  impl_->device,
            impl_->vulkan_queue,      impl_->queue_family, impl_->vulkan_rhi};
}

namespace {

uint64_t sum_of_heaps(const VkPhysicalDeviceMemoryProperties& memory, const VkDeviceSize* sizes) {
    uint64_t sum = 0;
    for (uint32_t i = 0; i < memory.memoryHeapCount; ++i) {
        if ((memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) sum += sizes[i];
    }
    return sum;
}

}  // namespace

uint64_t GpuDevice::used_memory() const {
    if (!impl_->knows_memory) return 0;
    VkPhysicalDeviceMemoryProperties memory{};
    const VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = impl_->memory_budget(memory);
    return sum_of_heaps(memory, budget.heapUsage);
}

uint64_t GpuDevice::memory_budget() const {
    if (!impl_->knows_memory) return 0;
    VkPhysicalDeviceMemoryProperties memory{};
    const VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = impl_->memory_budget(memory);
    return sum_of_heaps(memory, budget.heapBudget);
}

namespace {

[[noreturn]] void out_of_memory(const std::string& what) {
    std::fprintf(stderr,
                 "error: the GPU has no memory left for %s (use smaller images, a lower "
                 "render_scale, or close other programs that use the GPU)\n",
                 what.c_str());
    // Destructors would wait for a GPU that is in an unknown state.
    std::_Exit(1);
}

}  // namespace

nvrhi::TextureHandle create_texture(nvrhi::IDevice* device, const nvrhi::TextureDesc& desc) {
    nvrhi::TextureHandle texture = device->createTexture(desc);
    if (!texture) {
        out_of_memory("the texture \"" + desc.debugName + "\" of " + std::to_string(desc.width) +
                      " x " + std::to_string(desc.height) + " pixels");
    }
    return texture;
}

nvrhi::BufferHandle create_buffer(nvrhi::IDevice* device, const nvrhi::BufferDesc& desc) {
    nvrhi::BufferHandle buffer = device->createBuffer(desc);
    if (!buffer) {
        out_of_memory("the buffer \"" + desc.debugName + "\" of " +
                      std::to_string(desc.byteSize >> 20) + " MB");
    }
    return buffer;
}

std::vector<std::string> GpuDevice::messages() const {
    return impl_->log.copy();
}

Result<Image> GpuDevice::read_texture(nvrhi::ITexture* texture, uint32_t layer) {
    const nvrhi::TextureDesc& source = texture->getDesc();
    const nvrhi::FormatInfo& format = nvrhi::getFormatInfo(source.format);
    if (format.blockSize != 1 || format.hasStencil) {
        return Error{std::string("cannot read back texture format ") + format.name,
                     "copy it to an uncompressed texture without stencil first"};
    }

    nvrhi::TextureDesc desc;
    desc.width = source.width;
    desc.height = source.height;
    desc.format = source.format;
    desc.debugName = "readback";
    nvrhi::StagingTextureHandle staging =
        impl_->rhi->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
    if (!staging) return Error{"cannot allocate a readback texture", "capture a smaller region"};

    nvrhi::CommandListHandle commands = impl_->rhi->createCommandList();
    commands->open();
    commands->copyTexture(staging, nvrhi::TextureSlice(), texture,
                          nvrhi::TextureSlice().setArraySlice(layer));
    commands->close();
    impl_->rhi->executeCommandList(commands);
    if (!impl_->rhi->waitForIdle()) {
        return Error{"the GPU was lost during readback", "check messages() for the cause"};
    }

    size_t row_pitch = 0;
    const void* mapped = impl_->rhi->mapStagingTexture(staging, nvrhi::TextureSlice(),
                                                       nvrhi::CpuAccessMode::Read, &row_pitch);
    if (mapped == nullptr) return Error{"cannot map the readback texture", "retry the capture"};

    Image image;
    image.width = source.width;
    image.height = source.height;
    image.format = source.format;
    const size_t row_size = size_t{source.width} * format.bytesPerBlock;
    image.pixels.resize(row_size * source.height);
    for (size_t row = 0; row < source.height; ++row) {
        std::memcpy(image.pixels.data() + row * row_size,
                    static_cast<const std::byte*>(mapped) + row * row_pitch, row_size);
    }
    impl_->rhi->unmapStagingTexture(staging);
    impl_->rhi->runGarbageCollection();
    return image;
}

}  // namespace kiln
