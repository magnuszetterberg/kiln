#pragma once

#include <memory>

// Moves the mouse and presses keys on an X11 display, as a person would. Only for a virtual one.
class VirtualPlayer {
public:
    VirtualPlayer();
    ~VirtualPlayer();

    void place_mouse(int x, int y);
    void move_mouse(int x, int y);
    void mouse_button(bool down);
    void tap_escape();
    // Opens a window of another program, and goes there.
    void leave();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
