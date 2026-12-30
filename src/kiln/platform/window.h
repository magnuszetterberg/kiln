#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "kiln/core/result.h"
#include "kiln/sim/input.h"

namespace kiln {

// The game's window. Only one may exist at a time, on the main thread.
class Window {
public:
    static Result<std::unique_ptr<Window>> create(const std::string& title, uint32_t width,
                                                  uint32_t height);
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Handles pending events and passes changes of keys, mouse buttons, and gamepads to
    // the input.
    void poll(Input& input);
    bool should_close() const;
    void resize(uint32_t width, uint32_t height);
    // A click in the window then hides the mouse and holds on to it, until the player presses
    // escape or goes to another window. Meanwhile it moves without end, and otherwise not at all.
    void set_capture_mouse(bool capture);
    // For a captured mouse: how far it moves, and whether to go around the acceleration of the
    // desktop, if the system can do that.
    void set_mouse(float sensitivity, bool raw);
    // Keys that change between a window and the full screen. The game does not get them.
    void set_fullscreen_keys(std::vector<std::string> keys);

    struct Size {
        uint32_t width = 0;
        uint32_t height = 0;
        bool operator==(const Size&) const = default;
    };
    // In pixels. Zero while the window is minimized.
    Size size() const;

    // Vulkan instance extensions needed to draw into a window.
    static std::vector<std::string> vulkan_extensions();
    Result<VkSurfaceKHR> create_surface(VkInstance instance) const;

private:
    struct Impl;
    explicit Window(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

}  // namespace kiln
