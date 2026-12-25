#include "kiln/platform/window.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <string>

#include "kiln/render/presenter.h"
#include "kiln/render/renderer.h"

namespace {

std::string variable(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
}

}  // namespace

// Opens a window, so it only runs when asked to. scripts/ci runs it on a virtual display.
TEST_CASE("frames reach the window, also after resizing" *
          doctest::skip(variable("KILN_TEST_WINDOW") != "1")) {
    auto window = kiln::Window::create("kiln test", 160, 120);
    REQUIRE_MESSAGE(window.ok(), window.error().message);
    kiln::GpuDeviceOptions options;
    options.validation = variable("KILN_TEST_VALIDATION") != "0";
    options.device_name = variable("KILN_TEST_DEVICE");
    options.window_extensions = kiln::Window::vulkan_extensions();
    auto device = kiln::GpuDevice::create(options);
    REQUIRE_MESSAGE(device.ok(), device.error().message);
    {
        auto renderer = kiln::Renderer::create(*device.value(), 64, 64);
        REQUIRE(renderer.ok());
        auto presenter = kiln::Presenter::create(*device.value(), *window.value());
        REQUIRE_MESSAGE(presenter.ok(), presenter.error().message);
        kiln::RenderScene scene;
        scene.materials.resize(1);
        kiln::Input input;
        for (int frame = 0; frame < 30; ++frame) {
            if (frame == 10) window.value()->resize(320, 200);
            if (frame == 20) window.value()->resize(100, 140);
            window.value()->poll(input);
            renderer.value()->render(scene);
            const auto error = presenter.value()->present(renderer.value()->final_image());
            if (error) FAIL_CHECK(error->message);
        }
    }
    for (const std::string& message : device.value()->messages()) FAIL_CHECK(message);
}
