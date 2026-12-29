// In a file of its own, because the names in the headers of X11 collide with others.
#include "virtual_player.h"

#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <X11/keysym.h>

struct VirtualPlayer::Impl {
    Display* display = XOpenDisplay(nullptr);
};

VirtualPlayer::VirtualPlayer() : impl_(std::make_unique<Impl>()) {}

VirtualPlayer::~VirtualPlayer() {
    XCloseDisplay(impl_->display);
}

void VirtualPlayer::place_mouse(int x, int y) {
    XTestFakeMotionEvent(impl_->display, -1, x, y, CurrentTime);
    XSync(impl_->display, False);
}

void VirtualPlayer::move_mouse(int x, int y) {
    XTestFakeRelativeMotionEvent(impl_->display, x, y, CurrentTime);
    XSync(impl_->display, False);
}

void VirtualPlayer::mouse_button(bool down) {
    XTestFakeButtonEvent(impl_->display, 1, down ? True : False, CurrentTime);
    XSync(impl_->display, False);
}

void VirtualPlayer::tap_escape() {
    const KeyCode key = XKeysymToKeycode(impl_->display, XK_Escape);
    XTestFakeKeyEvent(impl_->display, key, True, CurrentTime);
    XTestFakeKeyEvent(impl_->display, key, False, CurrentTime);
    XSync(impl_->display, False);
}

void VirtualPlayer::leave() {
    Display* display = impl_->display;
    XSetWindowAttributes attributes{};
    attributes.override_redirect = True;
    const Window other =
        XCreateWindow(display, DefaultRootWindow(display), 500, 400, 50, 50, 0, CopyFromParent,
                      InputOutput, nullptr, CWOverrideRedirect, &attributes);
    XMapWindow(display, other);
    XSync(display, False);
    XSetInputFocus(display, other, RevertToParent, CurrentTime);
    XSync(display, False);
}
