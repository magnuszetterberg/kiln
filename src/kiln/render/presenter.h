#pragma once

#include <memory>
#include <optional>

#include "kiln/core/result.h"
#include "kiln/platform/window.h"
#include "kiln/render/gpu_device.h"

namespace kiln {

// Shows rendered images in a window. The device and window must outlive the presenter.
class Presenter {
public:
    static Result<std::unique_ptr<Presenter>> create(GpuDevice& device, const Window& window);
    ~Presenter();

    Presenter(const Presenter&) = delete;
    Presenter& operator=(const Presenter&) = delete;

    // Shows the texture, stretched to the window. Waits for the display's refresh. Does nothing
    // while the window is minimized.
    std::optional<Error> present(nvrhi::ITexture* image);

private:
    struct Impl;
    explicit Presenter(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

}  // namespace kiln
