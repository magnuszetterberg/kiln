#define VK_NO_PROTOTYPES
#include "kiln/platform/window.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <map>
#include <utility>

namespace kiln {
namespace {

std::string glfw_reason() {
    const char* text = nullptr;
    glfwGetError(&text);
    return text != nullptr ? text : "unknown reason";
}

const std::map<int, std::string>& key_map() {
    static const std::map<int, std::string> keys = [] {
        std::map<int, std::string> map = {{GLFW_KEY_LEFT, "left"},
                                          {GLFW_KEY_RIGHT, "right"},
                                          {GLFW_KEY_UP, "up"},
                                          {GLFW_KEY_DOWN, "down"},
                                          {GLFW_KEY_SPACE, "space"},
                                          {GLFW_KEY_ENTER, "enter"},
                                          {GLFW_KEY_KP_ENTER, "enter"},
                                          {GLFW_KEY_ESCAPE, "escape"},
                                          {GLFW_KEY_TAB, "tab"},
                                          {GLFW_KEY_BACKSPACE, "backspace"},
                                          {GLFW_KEY_LEFT_SHIFT, "shift"},
                                          {GLFW_KEY_RIGHT_SHIFT, "shift"},
                                          {GLFW_KEY_LEFT_CONTROL, "ctrl"},
                                          {GLFW_KEY_RIGHT_CONTROL, "ctrl"},
                                          {GLFW_KEY_LEFT_ALT, "alt"},
                                          {GLFW_KEY_RIGHT_ALT, "alt"}};
        for (int i = 0; i < 26; ++i)
            map[GLFW_KEY_A + i] = std::string(1, static_cast<char>('a' + i));
        for (int i = 0; i < 10; ++i)
            map[GLFW_KEY_0 + i] = std::string(1, static_cast<char>('0' + i));
        return map;
    }();
    return keys;
}

const std::map<int, std::string>& button_map() {
    static const std::map<int, std::string> buttons = {{GLFW_MOUSE_BUTTON_LEFT, "mouse_left"},
                                                       {GLFW_MOUSE_BUTTON_RIGHT, "mouse_right"},
                                                       {GLFW_MOUSE_BUTTON_MIDDLE, "mouse_middle"}};
    return buttons;
}

}  // namespace

struct Window::Impl {
    struct Change {
        std::string key;
        bool press;
    };

    static void record(GLFWwindow* window, const std::map<int, std::string>& names, int code,
                       int action) {
        const auto found = names.find(code);
        if (found == names.end() || action == GLFW_REPEAT) return;
        static_cast<Impl*>(glfwGetWindowUserPointer(window))
            ->changes.push_back({found->second, action == GLFW_PRESS});
    }

    GLFWwindow* window = nullptr;
    std::vector<Change> changes;
};

Window::Window(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Window::~Window() {
    glfwDestroyWindow(impl_->window);
    glfwTerminate();
}

Result<std::unique_ptr<Window>> Window::create(const std::string& title, uint32_t width,
                                               uint32_t height) {
    if (glfwInit() != GLFW_TRUE) {
        return Error{"cannot open a window: " + glfw_reason(),
                     "on a machine without a display, use --headless"};
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    auto impl = std::make_unique<Impl>();
    impl->window = glfwCreateWindow(static_cast<int>(width), static_cast<int>(height),
                                    title.c_str(), nullptr, nullptr);
    if (impl->window == nullptr) {
        const std::string reason = glfw_reason();
        glfwTerminate();
        return Error{"cannot open a window: " + reason, "use --headless to run without one"};
    }
    glfwSetWindowUserPointer(impl->window, impl.get());
    glfwSetKeyCallback(impl->window, [](GLFWwindow* window, int key, int, int action, int) {
        Impl::record(window, key_map(), key, action);
    });
    glfwSetMouseButtonCallback(impl->window, [](GLFWwindow* window, int button, int action, int) {
        Impl::record(window, button_map(), button, action);
    });
    return std::unique_ptr<Window>(new Window(std::move(impl)));
}

void Window::poll(Input& input) {
    glfwPollEvents();
    double x = 0.0;
    double y = 0.0;
    int window_width = 0;
    int window_height = 0;
    glfwGetCursorPos(impl_->window, &x, &y);
    glfwGetWindowSize(impl_->window, &window_width, &window_height);
    if (window_width > 0 && window_height > 0) {
        // The cursor is in window units, which differ from pixels on high-density displays.
        const Size pixels = size();
        input.move_mouse({static_cast<float>(x * pixels.width / window_width),
                          static_cast<float>(y * pixels.height / window_height)});
    }
    for (const Impl::Change& change : std::exchange(impl_->changes, {})) {
        if (change.press) {
            input.press(change.key);
        } else {
            input.release(change.key);
        }
    }
}

bool Window::should_close() const {
    return glfwWindowShouldClose(impl_->window) == GLFW_TRUE;
}

void Window::resize(uint32_t width, uint32_t height) {
    glfwSetWindowSize(impl_->window, static_cast<int>(width), static_cast<int>(height));
}

Window::Size Window::size() const {
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(impl_->window, &width, &height);
    return {static_cast<uint32_t>(std::max(width, 0)), static_cast<uint32_t>(std::max(height, 0))};
}

std::vector<std::string> Window::vulkan_extensions() {
    uint32_t count = 0;
    const char** names = glfwGetRequiredInstanceExtensions(&count);
    return names != nullptr ? std::vector<std::string>(names, names + count)
                            : std::vector<std::string>();
}

Result<VkSurfaceKHR> Window::create_surface(VkInstance instance) const {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (glfwCreateWindowSurface(instance, impl_->window, nullptr, &surface) != VK_SUCCESS) {
        return Error{"cannot draw into the window: " + glfw_reason(), "update the GPU driver"};
    }
    return surface;
}

}  // namespace kiln
