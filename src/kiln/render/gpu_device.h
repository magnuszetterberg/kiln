#pragma once

#include <nvrhi/nvrhi.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

struct VulkanHandles;

struct GpuDeviceOptions {
    // Case-sensitive part of the device name. Empty picks the fastest kind of device available.
    std::string device_name;
    // Enables the Vulkan validation layer and NVRHI's own validation.
    bool validation = false;
    // From Window::vulkan_extensions(). Leave empty to run without a window.
    std::vector<std::string> window_extensions = {};
};

struct GpuInfo {
    std::string name;
    bool software = false;
    bool mesh_shaders = false;
    bool wireframe = false;  // can draw only the edges of triangles
};

// Tightly packed pixels, top row first.
struct Image {
    uint32_t width = 0;
    uint32_t height = 0;
    nvrhi::Format format = nvrhi::Format::UNKNOWN;
    std::vector<std::byte> pixels;
};

// Use these instead of the functions of the device. A game cannot go on when the GPU has no memory
// left, so then they print what did not fit, and end the program.
nvrhi::TextureHandle create_texture(nvrhi::IDevice* device, const nvrhi::TextureDesc& desc);
nvrhi::BufferHandle create_buffer(nvrhi::IDevice* device, const nvrhi::BufferDesc& desc);

// A Vulkan device that needs no window, surface, or display server.
// Only one may be alive at a time.
class GpuDevice {
public:
    static Result<std::unique_ptr<GpuDevice>> create(const GpuDeviceOptions& options);
    ~GpuDevice();

    GpuDevice(const GpuDevice&) = delete;
    GpuDevice& operator=(const GpuDevice&) = delete;

    nvrhi::IDevice* rhi() const;
    const GpuInfo& info() const;
    VulkanHandles vulkan() const;

    // How many bytes of its own memory the GPU uses for this program. 0 if the driver cannot tell.
    uint64_t used_memory() const;
    // How much it could use right now, which depends on other programs. 0 if the driver cannot
    // tell.
    uint64_t memory_budget() const;

    // Copies mip 0 of one layer of a texture to the CPU. Waits for the GPU.
    Result<Image> read_texture(nvrhi::ITexture* texture, uint32_t layer = 0);

    // Errors and warnings reported by Vulkan and NVRHI since creation.
    std::vector<std::string> messages() const;

private:
    struct Impl;
    explicit GpuDevice(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

}  // namespace kiln
