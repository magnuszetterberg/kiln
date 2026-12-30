#include "kiln/platform/window.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>

#include "kiln/render/presenter.h"
#include "kiln/render/renderer.h"
#ifdef KILN_TEST_PLAYER
#include "virtual_player.h"
#endif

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

#ifdef KILN_TEST_PLAYER
// Takes over the mouse, so it must not run on the display of a person.
TEST_CASE("a click captures the mouse, and escape or another window lets go" *
          doctest::skip(variable("KILN_TEST_WINDOW") != "1" ||
                        !variable("WAYLAND_DISPLAY").empty())) {
    auto window = kiln::Window::create("kiln test", 400, 300);
    REQUIRE_MESSAGE(window.ok(), window.error().message);
    VirtualPlayer player;
    kiln::Input input;
    const auto settle = [&] {
        for (int i = 0; i < 20; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            window.value()->poll(input);
        }
    };
    const auto move = [&](int x, int y) {
        const glm::vec2 before = input.mouse();
        player.move_mouse(x, y);
        settle();
        return input.mouse() - before;
    };
    // Whether the game sees the button.
    const auto click = [&] {
        player.mouse_button(true);
        settle();
        const bool down = input.down("mouse_left");
        player.mouse_button(false);
        settle();
        return down;
    };
    const glm::vec2 still(0.0f);
    settle();
    player.place_mouse(60, 60);
    settle();
    CHECK(move(10, 5) != still);
    CHECK(click());

    window.value()->set_capture_mouse(true);
    CHECK(move(10, 5) == still);
    const glm::vec2 before = input.mouse();
    CHECK_FALSE(click());  // this one is for the window
    CHECK(input.mouse() == before);
    // Much farther than the screen is wide.
    for (int i = 0; i < 40; ++i) {
        player.move_mouse(100, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        window.value()->poll(input);
    }
    settle();
    CHECK(input.mouse().x > before.x + 3000.0f);
    CHECK(click());

    window.value()->set_mouse(0.1f, true);
    const float slow = move(100, 0).x;
    window.value()->set_mouse(1.0f, true);
    CHECK(slow > 0.0f);
    CHECK(move(100, 0).x == doctest::Approx(10.0f * slow).epsilon(0.05));

    const glm::vec2 captured = input.mouse();
    player.tap_escape();
    settle();
    CHECK(move(20, 20) == still);
    CHECK(input.mouse() == captured);

    click();
    CHECK(move(20, 0) != still);
    player.leave();
    settle();
    CHECK(move(20, 0) == still);
}
#endif
