#define VK_NO_PROTOTYPES
#include "kiln/render/gpu_device.h"

#include <doctest/doctest.h>
#include <vulkan/vulkan.h>

#include <cstdlib>
#include <cstring>
#include <string>

#include "kiln/platform/dynamic_library.h"

namespace {

std::string environment(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
}

// Set KILN_TEST_VALIDATION=0 to run on a machine without the Vulkan validation layers.
bool validation_enabled() {
    return environment("KILN_TEST_VALIDATION") != "0";
}

std::unique_ptr<kiln::GpuDevice> make_device() {
    kiln::GpuDeviceOptions options;
    options.validation = validation_enabled();
    options.device_name = environment("KILN_TEST_DEVICE");
    auto result = kiln::GpuDevice::create(options);
    if (!result.ok()) FAIL(result.error().message << " (" << result.error().hint << ")");
    MESSAGE("device: " << result.value()->info().name);
    return std::move(result.value());
}

nvrhi::TextureHandle make_target(kiln::GpuDevice& device, uint32_t width, uint32_t height,
                                 nvrhi::Format format) {
    nvrhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = format;
    desc.isRenderTarget = true;
    desc.initialState = nvrhi::ResourceStates::RenderTarget;
    desc.keepInitialState = true;
    desc.debugName = "target";
    return device.rhi()->createTexture(desc);
}

void clear(kiln::GpuDevice& device, nvrhi::ITexture* target, const nvrhi::Color& color) {
    nvrhi::CommandListHandle commands = device.rhi()->createCommandList();
    commands->open();
    commands->clearTextureFloat(target, nvrhi::AllSubresources, color);
    commands->close();
    device.rhi()->executeCommandList(commands);
}

void check_no_messages(const kiln::GpuDevice& device) {
    for (const std::string& message : device.messages()) FAIL_CHECK(message);
}

}  // namespace

TEST_CASE("a cleared 8-bit target reads back exactly") {
    auto device = make_device();
    // An odd width makes the driver's row pitch differ from the packed row size.
    auto target = make_target(*device, 37, 19, nvrhi::Format::RGBA8_UNORM);
    clear(*device, target, nvrhi::Color(1.0f, 0.0f, 0.2f, 1.0f));

    auto image = device->read_texture(target);
    REQUIRE(image.ok());
    CHECK(image.value().width == 37);
    CHECK(image.value().height == 19);
    REQUIRE(image.value().pixels.size() == 37u * 19u * 4u);
    const std::byte expected[4] = {std::byte{255}, std::byte{0}, std::byte{51}, std::byte{255}};
    size_t wrong = 0;
    for (size_t i = 0; i < image.value().pixels.size(); i += 4) {
        if (std::memcmp(&image.value().pixels[i], expected, 4) != 0) ++wrong;
    }
    CHECK(wrong == 0);
    check_no_messages(*device);
}

TEST_CASE("HDR values above one survive readback") {
    auto device = make_device();
    auto target = make_target(*device, 8, 8, nvrhi::Format::RGBA32_FLOAT);
    clear(*device, target, nvrhi::Color(12.5f, -3.0f, 0.25f, 1.0f));

    auto image = device->read_texture(target);
    REQUIRE(image.ok());
    float last[4] = {};
    REQUIRE(image.value().pixels.size() == 8u * 8u * sizeof(last));
    std::memcpy(last, image.value().pixels.data() + 63 * sizeof(last), sizeof(last));
    CHECK(last[0] == 12.5f);
    CHECK(last[1] == -3.0f);
    CHECK(last[2] == 0.25f);
    CHECK(last[3] == 1.0f);
    check_no_messages(*device);
}

TEST_CASE("reading a stencil texture fails with a hint") {
    auto device = make_device();
    auto target = make_target(*device, 4, 4, nvrhi::Format::D32S8);
    auto image = device->read_texture(target);
    REQUIRE_FALSE(image.ok());
    CHECK(image.error().message.find("D32") != std::string::npos);
    CHECK_FALSE(image.error().hint.empty());
}

TEST_CASE("NVRHI usage errors are reported" * doctest::skip(!validation_enabled())) {
    auto device = make_device();
    nvrhi::TextureDesc desc;
    desc.width = 0;
    desc.format = nvrhi::Format::RGBA8_UNORM;
    desc.debugName = "zero width";
    device->rhi()->createTexture(desc);
    CHECK_FALSE(device->messages().empty());
}

TEST_CASE("Vulkan usage errors are reported" * doctest::skip(!validation_enabled())) {
    auto device = make_device();
    auto library = kiln::DynamicLibrary::open(kiln::vulkan_library_name());
    REQUIRE(library.ok());
    const auto get_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        library.value().symbol("vkGetInstanceProcAddr"));
    VkInstance instance = device->rhi()->getNativeObject(nvrhi::ObjectTypes::VK_Instance);
    VkDevice native = device->rhi()->getNativeObject(nvrhi::ObjectTypes::VK_Device);
    const auto create = reinterpret_cast<PFN_vkCreateFence>(get_proc(instance, "vkCreateFence"));
    const auto destroy = reinterpret_cast<PFN_vkDestroyFence>(get_proc(instance, "vkDestroyFence"));

    VkFenceCreateInfo wrong_type{};
    wrong_type.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    VkFence fence = VK_NULL_HANDLE;
    create(native, &wrong_type, nullptr, &fence);
    destroy(native, fence, nullptr);
    CHECK_FALSE(device->messages().empty());
}

TEST_CASE("an unknown device name lists the available devices") {
    kiln::GpuDeviceOptions options;
    options.device_name = "no such gpu";
    auto result = kiln::GpuDevice::create(options);
    REQUIRE_FALSE(result.ok());
    CHECK(result.error().message.find("no such gpu") != std::string::npos);
    CHECK(result.error().hint.find("available devices: ") == 0);
}
