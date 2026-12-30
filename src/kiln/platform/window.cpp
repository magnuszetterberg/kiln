#define VK_NO_PROTOTYPES
#include "kiln/platform/window.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <glm/glm.hpp>
#include <iterator>
#include <map>
#include <optional>
#include <utility>

#include "kiln/core/text.h"
#include "kiln/platform/dynamic_library.h"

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
                                          {GLFW_KEY_ESCAPE, "escape"},
                                          {GLFW_KEY_TAB, "tab"},
                                          {GLFW_KEY_BACKSPACE, "backspace"},
                                          {GLFW_KEY_LEFT_SHIFT, "shift"},
                                          {GLFW_KEY_RIGHT_SHIFT, "shift"},
                                          {GLFW_KEY_LEFT_CONTROL, "ctrl"},
                                          {GLFW_KEY_RIGHT_CONTROL, "ctrl"},
                                          {GLFW_KEY_LEFT_ALT, "alt"},
                                          {GLFW_KEY_RIGHT_ALT, "alt"}};
        const std::pair<int, const char*> others[] = {
            {GLFW_KEY_INSERT, "insert"},
            {GLFW_KEY_DELETE, "delete"},
            {GLFW_KEY_HOME, "home"},
            {GLFW_KEY_END, "end"},
            {GLFW_KEY_PAGE_UP, "page_up"},
            {GLFW_KEY_PAGE_DOWN, "page_down"},
            {GLFW_KEY_COMMA, "comma"},
            {GLFW_KEY_PERIOD, "period"},
            {GLFW_KEY_SLASH, "slash"},
            {GLFW_KEY_SEMICOLON, "semicolon"},
            {GLFW_KEY_APOSTROPHE, "apostrophe"},
            {GLFW_KEY_LEFT_BRACKET, "left_bracket"},
            {GLFW_KEY_RIGHT_BRACKET, "right_bracket"},
            {GLFW_KEY_MINUS, "minus"},
            {GLFW_KEY_EQUAL, "equal"},
            {GLFW_KEY_GRAVE_ACCENT, "backquote"},
            {GLFW_KEY_BACKSLASH, "backslash"},
            {GLFW_KEY_KP_ENTER, "numpad_enter"},
            {GLFW_KEY_KP_ADD, "numpad_add"},
            {GLFW_KEY_KP_SUBTRACT, "numpad_subtract"},
        };
        map.insert(std::begin(others), std::end(others));
        for (int i = 0; i < 10; ++i) map[GLFW_KEY_KP_0 + i] = "numpad_" + std::to_string(i);
        for (int i = 0; i < 12; ++i) map[GLFW_KEY_F1 + i] = "f" + std::to_string(i + 1);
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

// Sticks rest a little off center, and rarely reach the very edge. Works on both axes at once, so
// that diagonals feel the same.
glm::vec2 without_dead_zone(glm::vec2 stick) {
    constexpr float kDead = 0.15f;
    constexpr float kFull = 0.95f;
    const float length = glm::length(stick);
    if (length <= kDead) return glm::vec2(0.0f);
    return stick / length * std::min((length - kDead) / (kFull - kDead), 1.0f);
}

void poll_gamepads(Input& input) {
    int number = 0;
    for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST && number < kMaxGamepads; ++id) {
        GLFWgamepadstate state;
        if (glfwJoystickIsGamepad(id) != GLFW_TRUE ||
            glfwGetGamepadState(id, &state) != GLFW_TRUE) {
            continue;
        }
        input.set_connected(number, true);
        for (size_t i = 0; i < gamepad_buttons().size(); ++i) {
            const std::string name = gamepad_name(number, gamepad_buttons()[i]);
            if (state.buttons[i] == GLFW_PRESS) {
                input.press(name);
            } else {
                input.release(name);
            }
        }
        const auto set = [&](const char* axis, float value) {
            input.set_axis(gamepad_name(number, axis), value);
        };
        // GLFW counts down as positive, and triggers from -1 to 1.
        const glm::vec2 left = without_dead_zone(
            {state.axes[GLFW_GAMEPAD_AXIS_LEFT_X], -state.axes[GLFW_GAMEPAD_AXIS_LEFT_Y]});
        const glm::vec2 right = without_dead_zone(
            {state.axes[GLFW_GAMEPAD_AXIS_RIGHT_X], -state.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y]});
        set("left_x", left.x);
        set("left_y", left.y);
        set("right_x", right.x);
        set("right_y", right.y);
        set("left_trigger", 0.5f + 0.5f * state.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER]);
        set("right_trigger", 0.5f + 0.5f * state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER]);
        ++number;
    }
    for (; number < kMaxGamepads; ++number) {
        if (!input.connected(number)) continue;
        // Unplugged: let go of everything.
        input.set_connected(number, false);
        for (const std::string& button : gamepad_buttons()) {
            input.release(gamepad_name(number, button));
        }
        for (const std::string& axis : gamepad_axes()) {
            input.set_axis(gamepad_name(number, axis), 0.0f);
        }
    }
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

    // Between a window and the whole screen that it is on.
    void toggle_fullscreen() {
        if (glfwGetWindowMonitor(window) != nullptr) {
            glfwSetWindowMonitor(window, nullptr, x, y, width, height, GLFW_DONT_CARE);
            return;
        }
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
        if (mode == nullptr) return;
        glfwGetWindowPos(window, &x, &y);
        glfwGetWindowSize(window, &width, &height);
        glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
    }

    void hold_mouse(bool hold) {
        if (hold == held) return;
        held = hold;
        glfwSetInputMode(window, GLFW_CURSOR, hold ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        if (glfwRawMouseMotionSupported() == GLFW_TRUE) {
            glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, hold && raw ? GLFW_TRUE : GLFW_FALSE);
        }
        // The system may put the cursor somewhere else now, which is not a movement.
        glfwGetCursorPos(window, &cursor.x, &cursor.y);
        cursor_moved = glfwGetTime();
    }

    std::optional<DynamicLibrary> vulkan;  // GLFW calls into it until it ends
    GLFWwindow* window = nullptr;
    std::vector<Change> changes;
    std::string typed;
    float scrolled = 0.0f;
    // Of the window before it filled the screen.
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    glm::dvec2 cursor{0.0};
    double cursor_moved = 0.0;  // time in seconds
    bool capture = false;       // on a click
    bool held = false;
    glm::dvec2 mouse{0.0};  // for the game, if it captures the mouse
    float sensitivity = 1.0f;
    bool raw = true;
    std::vector<std::string> fullscreen_keys = {"f11"};
};

Window::Window(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Window::~Window() {
    glfwDestroyWindow(impl_->window);
    glfwTerminate();
}

Result<std::unique_ptr<Window>> Window::create(const std::string& title, uint32_t width,
                                               uint32_t height) {
    auto impl = std::make_unique<Impl>();
    // GLFW does not know all the places where Kiln looks.
    if (Result<DynamicLibrary> vulkan = open_vulkan(); vulkan.ok()) {
        impl->vulkan = std::move(vulkan.value());
    }
    glfwInitVulkanLoader(impl->vulkan ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(
                                            impl->vulkan->symbol("vkGetInstanceProcAddr"))
                                      : nullptr);
    // Otherwise, GLFW changes the current folder when it runs inside of an app.
    glfwInitHint(GLFW_COCOA_CHDIR_RESOURCES, GLFW_FALSE);
    if (glfwInit() != GLFW_TRUE) {
        return Error{"cannot open a window: " + glfw_reason(),
                     "on a machine without a display, use --headless"};
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    impl->window = glfwCreateWindow(static_cast<int>(width), static_cast<int>(height),
                                    title.c_str(), nullptr, nullptr);
    if (impl->window == nullptr) {
        const std::string reason = glfw_reason();
        glfwTerminate();
        return Error{"cannot open a window: " + reason, "use --headless to run without one"};
    }
    glfwSetWindowUserPointer(impl->window, impl.get());
    glfwSetKeyCallback(impl->window, [](GLFWwindow* window, int key, int, int action, int) {
        Impl& self = *static_cast<Impl*>(glfwGetWindowUserPointer(window));
        const auto name = key_map().find(key);
        const std::vector<std::string>& toggles = self.fullscreen_keys;
        if (name != key_map().end() &&
            std::find(toggles.begin(), toggles.end(), name->second) != toggles.end()) {
            if (action == GLFW_PRESS) self.toggle_fullscreen();
            return;
        }
        if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
            self.hold_mouse(false);
        }
        Impl::record(window, key_map(), key, action);
    });
    glfwSetMouseButtonCallback(impl->window, [](GLFWwindow* window, int button, int action, int) {
        Impl& self = *static_cast<Impl*>(glfwGetWindowUserPointer(window));
        if (self.capture && !self.held) {
            // This click is for the window, not for the game.
            if (action == GLFW_PRESS) self.hold_mouse(true);
            return;
        }
        Impl::record(window, button_map(), button, action);
    });
    glfwSetWindowFocusCallback(impl->window, [](GLFWwindow* window, int focused) {
        if (focused == GLFW_TRUE) return;
        static_cast<Impl*>(glfwGetWindowUserPointer(window))->hold_mouse(false);
    });
    glfwSetCharCallback(impl->window, [](GLFWwindow* window, unsigned int character) {
        append_utf8(static_cast<Impl*>(glfwGetWindowUserPointer(window))->typed, character);
    });
    glfwSetScrollCallback(impl->window, [](GLFWwindow* window, double, double steps) {
        static_cast<Impl*>(glfwGetWindowUserPointer(window))->scrolled += static_cast<float>(steps);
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
    // A cursor that lies still is in the way.
    constexpr double kHideAfter = 2.0;
    if (glm::dvec2(x, y) != impl_->cursor) impl_->cursor_moved = glfwGetTime();
    if (impl_->held) {
        impl_->mouse +=
            (glm::dvec2(x, y) - impl_->cursor) * static_cast<double>(impl_->sensitivity);
    }
    impl_->cursor = {x, y};
    if (!impl_->held) {
        const bool hide = glfwGetTime() - impl_->cursor_moved > kHideAfter;
        glfwSetInputMode(impl_->window, GLFW_CURSOR,
                         hide ? GLFW_CURSOR_HIDDEN : GLFW_CURSOR_NORMAL);
    }
    if (impl_->capture) {
        x = impl_->mouse.x;
        y = impl_->mouse.y;
    }
    if (window_width > 0 && window_height > 0) {
        // The cursor is in window units, which differ from pixels on high-density displays.
        const Size pixels = size();
        const glm::vec2 place(static_cast<float>(x * pixels.width / window_width),
                              static_cast<float>(y * pixels.height / window_height));
        input.move_mouse(place - input.screen_corner());
    }
    poll_gamepads(input);
    input.type(std::exchange(impl_->typed, {}));
    if (impl_->scrolled != 0.0f) input.scroll(std::exchange(impl_->scrolled, 0.0f));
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

void Window::set_capture_mouse(bool capture) {
    if (capture && !impl_->capture) impl_->mouse = impl_->cursor;
    impl_->capture = capture;
    if (!capture) impl_->hold_mouse(false);
}

void Window::set_mouse(float sensitivity, bool raw) {
    impl_->sensitivity = sensitivity;
    impl_->raw = raw;
}

void Window::set_fullscreen_keys(std::vector<std::string> keys) {
    impl_->fullscreen_keys = std::move(keys);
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
