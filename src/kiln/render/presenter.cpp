#define VK_NO_PROTOTYPES
#include "kiln/render/presenter.h"

#include <nvrhi/vulkan.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "kiln/render/shaders.h"
#include "kiln/render/vulkan_handles.h"

namespace kiln {
namespace {

constexpr size_t kFramesInFlight = 2;

Error swapchain_error(const char* call, VkResult result) {
    return {std::string(call) + " failed with VkResult " + std::to_string(result),
            "update the GPU driver"};
}

}  // namespace

struct Presenter::Impl {
    Impl(GpuDevice& gpu, const Window& target)
        : handles(gpu.vulkan()), rhi(gpu.rhi()), window(target) {
        load(vkGetPhysicalDeviceSurfaceSupportKHR, "vkGetPhysicalDeviceSurfaceSupportKHR");
        load(vkGetPhysicalDeviceSurfaceCapabilitiesKHR,
             "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        load(vkGetPhysicalDeviceSurfaceFormatsKHR, "vkGetPhysicalDeviceSurfaceFormatsKHR");
        load(vkDestroySurfaceKHR, "vkDestroySurfaceKHR");
        load(vkCreateSwapchainKHR, "vkCreateSwapchainKHR");
        load(vkDestroySwapchainKHR, "vkDestroySwapchainKHR");
        load(vkGetSwapchainImagesKHR, "vkGetSwapchainImagesKHR");
        load(vkAcquireNextImageKHR, "vkAcquireNextImageKHR");
        load(vkQueuePresentKHR, "vkQueuePresentKHR");
        load(vkQueueWaitIdle, "vkQueueWaitIdle");
        load(vkCreateSemaphore, "vkCreateSemaphore");
        load(vkDestroySemaphore, "vkDestroySemaphore");
    }
    ~Impl();
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    template <typename Function>
    void load(Function& function, const char* name) {
        function = reinterpret_cast<Function>(handles.get_instance_proc(handles.instance, name));
    }

    std::optional<Error> choose_format();
    std::optional<Error> create_swapchain(Window::Size size);
    void destroy_swapchain();
    VkSemaphore make_semaphore() const;
    void draw(nvrhi::ITexture* image, uint32_t index);

    VulkanHandles handles;
    nvrhi::IDevice* rhi;
    const Window& window;

    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSurfaceFormatKHR surface_format{};
    nvrhi::Format format = nvrhi::Format::UNKNOWN;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    Window::Size built_for;
    bool outdated = false;

    struct Target {
        nvrhi::TextureHandle texture;
        nvrhi::FramebufferHandle framebuffer;
        VkSemaphore rendered = VK_NULL_HANDLE;
    };
    std::vector<Target> targets;

    struct Frame {
        VkSemaphore acquired = VK_NULL_HANDLE;
        nvrhi::EventQueryHandle finished;
        bool used = false;
    };
    std::array<Frame, kFramesInFlight> frames;
    size_t frame_index = 0;

    nvrhi::CommandListHandle commands;
    nvrhi::BindingLayoutHandle layout;
    nvrhi::SamplerHandle sampler;
    nvrhi::GraphicsPipelineHandle pipeline;
    nvrhi::ShaderHandle vertex_shader;
    nvrhi::ShaderHandle pixel_shader;

    PFN_vkGetPhysicalDeviceSurfaceSupportKHR vkGetPhysicalDeviceSurfaceSupportKHR = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR vkGetPhysicalDeviceSurfaceCapabilitiesKHR =
        nullptr;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR vkGetPhysicalDeviceSurfaceFormatsKHR = nullptr;
    PFN_vkDestroySurfaceKHR vkDestroySurfaceKHR = nullptr;
    PFN_vkCreateSwapchainKHR vkCreateSwapchainKHR = nullptr;
    PFN_vkDestroySwapchainKHR vkDestroySwapchainKHR = nullptr;
    PFN_vkGetSwapchainImagesKHR vkGetSwapchainImagesKHR = nullptr;
    PFN_vkAcquireNextImageKHR vkAcquireNextImageKHR = nullptr;
    PFN_vkQueuePresentKHR vkQueuePresentKHR = nullptr;
    PFN_vkQueueWaitIdle vkQueueWaitIdle = nullptr;
    PFN_vkCreateSemaphore vkCreateSemaphore = nullptr;
    PFN_vkDestroySemaphore vkDestroySemaphore = nullptr;
};

Presenter::Impl::~Impl() {
    destroy_swapchain();
    for (Frame& frame : frames) {
        if (frame.acquired != VK_NULL_HANDLE) {
            vkDestroySemaphore(handles.device, frame.acquired, nullptr);
        }
    }
    if (surface != VK_NULL_HANDLE) vkDestroySurfaceKHR(handles.instance, surface, nullptr);
}

VkSemaphore Presenter::Impl::make_semaphore() const {
    VkSemaphoreCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    VkSemaphore semaphore = VK_NULL_HANDLE;
    vkCreateSemaphore(handles.device, &create, nullptr, &semaphore);
    return semaphore;
}

std::optional<Error> Presenter::Impl::choose_format() {
    VkBool32 supported = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(handles.physical_device, handles.queue_family, surface,
                                         &supported);
    if (supported != VK_TRUE) {
        return Error{"this GPU cannot show images in the window",
                     "choose the GPU the display is connected to with --gpu"};
    }
    uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(handles.physical_device, surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(handles.physical_device, surface, &count, formats.data());
    for (const VkSurfaceFormatKHR& candidate : formats) {
        if (candidate.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) continue;
        if (candidate.format == VK_FORMAT_B8G8R8A8_SRGB) format = nvrhi::Format::SBGRA8_UNORM;
        if (candidate.format == VK_FORMAT_R8G8B8A8_SRGB) format = nvrhi::Format::SRGBA8_UNORM;
        if (format == nvrhi::Format::UNKNOWN) continue;
        surface_format = candidate;
        return std::nullopt;
    }
    return Error{"the display offers no 8-bit sRGB format", "update the GPU driver"};
}

void Presenter::Impl::destroy_swapchain() {
    rhi->waitForIdle();
    vkQueueWaitIdle(handles.queue);
    std::vector<VkSemaphore> semaphores;
    for (const Target& target : targets) semaphores.push_back(target.rendered);
    targets.clear();
    rhi->runGarbageCollection();
    if (swapchain != VK_NULL_HANDLE) vkDestroySwapchainKHR(handles.device, swapchain, nullptr);
    swapchain = VK_NULL_HANDLE;
    for (VkSemaphore semaphore : semaphores) {
        vkDestroySemaphore(handles.device, semaphore, nullptr);
    }
}

std::optional<Error> Presenter::Impl::create_swapchain(Window::Size size) {
    destroy_swapchain();
    VkSurfaceCapabilitiesKHR limits{};
    VkResult result =
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(handles.physical_device, surface, &limits);
    if (result != VK_SUCCESS) {
        return swapchain_error("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", result);
    }
    VkExtent2D extent = limits.currentExtent;
    if (extent.width == std::numeric_limits<uint32_t>::max()) {
        extent.width =
            std::clamp(size.width, limits.minImageExtent.width, limits.maxImageExtent.width);
        extent.height =
            std::clamp(size.height, limits.minImageExtent.height, limits.maxImageExtent.height);
    }
    built_for = size;
    outdated = false;
    if (extent.width == 0 || extent.height == 0) return std::nullopt;

    VkSwapchainCreateInfoKHR create{};
    create.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    create.surface = surface;
    create.minImageCount = std::max(limits.minImageCount, uint32_t{3});
    if (limits.maxImageCount > 0) {
        create.minImageCount = std::min(create.minImageCount, limits.maxImageCount);
    }
    create.imageFormat = surface_format.format;
    create.imageColorSpace = surface_format.colorSpace;
    create.imageExtent = extent;
    create.imageArrayLayers = 1;
    create.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    create.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    create.preTransform = limits.currentTransform;
    create.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if ((limits.supportedCompositeAlpha & create.compositeAlpha) == 0) {
        create.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    }
    create.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    create.clipped = VK_TRUE;
    result = vkCreateSwapchainKHR(handles.device, &create, nullptr, &swapchain);
    if (result != VK_SUCCESS) return swapchain_error("vkCreateSwapchainKHR", result);

    uint32_t count = 0;
    vkGetSwapchainImagesKHR(handles.device, swapchain, &count, nullptr);
    std::vector<VkImage> images(count);
    vkGetSwapchainImagesKHR(handles.device, swapchain, &count, images.data());
    for (VkImage image : images) {
        nvrhi::TextureDesc desc;
        desc.width = extent.width;
        desc.height = extent.height;
        desc.format = format;
        desc.isRenderTarget = true;
        desc.debugName = "window";
        Target target;
        target.texture = rhi->createHandleForNativeTexture(nvrhi::ObjectTypes::VK_Image,
                                                           nvrhi::Object(image), desc);
        target.framebuffer =
            rhi->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(target.texture));
        target.rendered = make_semaphore();
        targets.push_back(target);
    }
    if (pipeline) return std::nullopt;

    nvrhi::GraphicsPipelineDesc desc;
    desc.VS = vertex_shader;
    desc.PS = pixel_shader;
    desc.bindingLayouts = {layout};
    desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    desc.renderState.depthStencilState.depthTestEnable = false;
    desc.renderState.depthStencilState.depthWriteEnable = false;
    pipeline = rhi->createGraphicsPipeline(desc, targets[0].framebuffer->getFramebufferInfo());
    if (!pipeline) return Error{"cannot create the window pipeline", "update the GPU driver"};
    return std::nullopt;
}

void Presenter::Impl::draw(nvrhi::ITexture* image, uint32_t index) {
    const Target& target = targets[index];
    const nvrhi::TextureDesc& size = target.texture->getDesc();
    nvrhi::BindingSetDesc resources;
    resources.addItem(nvrhi::BindingSetItem::Texture_SRV(0, image));
    resources.addItem(nvrhi::BindingSetItem::Sampler(0, sampler));

    // The state below only holds a raw pointer, so this must outlive it.
    const nvrhi::BindingSetHandle bindings = rhi->createBindingSet(resources, layout);

    commands->open();
    // The old contents are not needed, and Common maps to Vulkan's undefined layout.
    commands->beginTrackingTextureState(target.texture, nvrhi::AllSubresources,
                                        nvrhi::ResourceStates::Common);
    nvrhi::GraphicsState state;
    state.pipeline = pipeline;
    state.framebuffer = target.framebuffer;
    state.bindings = {bindings};
    state.viewport.addViewportAndScissorRect(
        nvrhi::Viewport(static_cast<float>(size.width), static_cast<float>(size.height)));
    commands->setGraphicsState(state);
    nvrhi::DrawArguments triangle;
    triangle.vertexCount = 3;
    commands->draw(triangle);
    commands->setTextureState(target.texture, nvrhi::AllSubresources,
                              nvrhi::ResourceStates::Present);
    commands->commitBarriers();
    commands->close();
    rhi->executeCommandList(commands);
}

Presenter::Presenter(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Presenter::~Presenter() = default;

Result<std::unique_ptr<Presenter>> Presenter::create(GpuDevice& device, const Window& window) {
    auto impl = std::make_unique<Impl>(device, window);
    const Result<VkSurfaceKHR> surface = window.create_surface(impl->handles.instance);
    if (!surface.ok()) return surface.error();
    impl->surface = surface.value();
    if (auto error = impl->choose_format()) return *error;

    impl->commands = impl->rhi->createCommandList();
    for (Impl::Frame& frame : impl->frames) {
        frame.acquired = impl->make_semaphore();
        frame.finished = impl->rhi->createEventQuery();
    }
    nvrhi::SamplerDesc sampler;
    sampler.setAllFilters(true);
    impl->sampler = impl->rhi->createSampler(sampler);
    nvrhi::BindingLayoutDesc layout;
    layout.visibility = nvrhi::ShaderType::Pixel;
    layout.bindings = {nvrhi::BindingLayoutItem::Texture_SRV(0),
                       nvrhi::BindingLayoutItem::Sampler(0)};
    impl->layout = impl->rhi->createBindingLayout(layout);
    const auto shader = [&](const ShaderCode& code, nvrhi::ShaderType type) {
        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.debugName = code.name;
        return impl->rhi->createShader(desc, code.words, code.size);
    };
    impl->vertex_shader = shader(shaders::fullscreen_vert(), nvrhi::ShaderType::Vertex);
    impl->pixel_shader = shader(shaders::present_frag(), nvrhi::ShaderType::Pixel);
    return std::unique_ptr<Presenter>(new Presenter(std::move(impl)));
}

std::optional<Error> Presenter::present(nvrhi::ITexture* image) {
    Impl& p = *impl_;
    const Window::Size size = p.window.size();
    if (size.width == 0 || size.height == 0) return std::nullopt;
    if (p.swapchain == VK_NULL_HANDLE || p.outdated || size != p.built_for) {
        if (auto error = p.create_swapchain(size)) return error;
        if (p.swapchain == VK_NULL_HANDLE) return std::nullopt;
    }

    // Waiting for the frame before last keeps latency low and makes its semaphore reusable.
    Impl::Frame& frame = p.frames[p.frame_index];
    if (frame.used) p.rhi->waitEventQuery(frame.finished);
    uint32_t index = 0;
    VkResult result =
        p.vkAcquireNextImageKHR(p.handles.device, p.swapchain, std::numeric_limits<uint64_t>::max(),
                                frame.acquired, VK_NULL_HANDLE, &index);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        p.outdated = true;
        return std::nullopt;
    }
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
        return swapchain_error("vkAcquireNextImageKHR", result);
    }

    const VkSemaphore rendered = p.targets[index].rendered;
    p.handles.rhi->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, frame.acquired, 0);
    p.handles.rhi->queueSignalSemaphore(nvrhi::CommandQueue::Graphics, rendered, 0);
    p.draw(image, index);
    p.rhi->resetEventQuery(frame.finished);
    p.rhi->setEventQuery(frame.finished, nvrhi::CommandQueue::Graphics);
    frame.used = true;
    p.frame_index = (p.frame_index + 1) % kFramesInFlight;

    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &rendered;
    present.swapchainCount = 1;
    present.pSwapchains = &p.swapchain;
    present.pImageIndices = &index;
    result = p.vkQueuePresentKHR(p.handles.queue, &present);
    p.rhi->runGarbageCollection();
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        p.outdated = true;
    } else if (result != VK_SUCCESS) {
        return swapchain_error("vkQueuePresentKHR", result);
    }
    return std::nullopt;
}

}  // namespace kiln
