#ifndef DIESEL_MACOS_WINDOW_HPP
#define DIESEL_MACOS_WINDOW_HPP

#include <diesel/window.hpp>

#include <cstdint>
#include <functional>

namespace diesel {

// Pimpl at namespace scope (not nested) so the ObjC implementation can hold
// the type without the public header seeing a single AppKit symbol. Only a
// forward declaration is exposed here; the full definition (and every
// @interface) lives in the .mm, so this header stays free of Cocoa includes
// — consumers of diesel don't inherit the platform coupling (the
// wayland_window.hpp precedent).
struct MacOSWindowImpl;

// M1: the hand-rolled macOS window — diesel's second real display. Implements
// the Window seam with hand-rolled Cocoa: bootstraps NSApplication, creates a
// TRANSPARENT NSWindow (the Chief's ruling: true transparency is
// non-negotiable), presents offscreen Skia-rendered pixels as a CGImage on a
// layer-backed content view, and MEASURES the device pixel ratio (backing
// scale), the content size (the window's own bounds), and the refresh rate
// (the display mode of the screen the window sits on) — never hardcoded.
//
// The frame loop's contract is the Window seam's: create() maps the window,
// present() uploads an ARGB8888 premul buffer, dispatch()/wait_for_event()
// pump the Cocoa run loop (CFRunLoopRunInMode — the interrupt-driven wait,
// the wayland_window poll(2) precedent), and the input handlers carry
// NSEvents into the seam's neutral KeyEvent/PointerEvent (the key code is
// mapped to the evdev code the Wayland window passes through — one neutral
// namespace, two backends).
//
// Threading: the App's frame loop runs on the thread that called run() —
// normally main(), where Cocoa lives. present()/dispatch()/wait_for_event()
// touch AppKit and require that same thread (the App's contract, not this
// window's invention).
class MacOSWindow : public Window {
public:
    MacOSWindow();
    ~MacOSWindow() override;

    MacOSWindow(const MacOSWindow&) = delete;
    MacOSWindow& operator=(const MacOSWindow&) = delete;

    // Bootstrap NSApplication and create the transparent window at the given
    // content size (points). Returns false on failure (no window server /
    // no display — headless, or an SSH session without a GUI).
    bool create(int width, int height) override;

    // Present an RGBA pixel buffer (width*height*4 bytes, ARGB8888 premul —
    // the compositor's offscreen surface read back). Wraps it in a CGImage
    // (kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst — the
    // exact match for ARGB8888 on little-endian, zero conversion) and hands
    // it to the content view's layer. The pixels are copied once: the layer
    // draws asynchronously, so the caller's buffer dies with the call.
    bool present(const uint8_t* pixels, int width, int height) override;

    // Drain pending Cocoa events (resize, input, close) with a non-blocking
    // run-loop pass, so the window stays live. The seam reports, the App
    // decides (the wayland_window dispatch precedent).
    void dispatch() override;

    // The refresh rate of the display this window sits on, in Hz — measured
    // from the display mode of the window's own screen (CGDisplayModeGetRefresh
    // Rate), never hardcoded. 0.0 when the mode reports none. The App's frame
    // pacing targets this (the refresh_rate() law).
    float refresh_rate() const override;

    // The content size in POINTS (the logical geometry the window's content
    // view reports). True once the window exists — macOS has no deferred
    // configure like Wayland's; the size is live from create on, and a user
    // resize updates it with the view's bounds.
    bool content_size(int& width, int& height) const override;

    // The device pixel ratio — the window's backing scale factor (2.0 on a
    // Retina display), MEASURED from the window server, never hardcoded. The
    // App multiplies the logical content size by this to render at PHYSICAL
    // resolution (the blurry-text fix, the pixel_ratio() law).
    float pixel_ratio() const override;

    // The idle-wake, macOS-idiomatic: CFRunLoopRunInMode blocks the thread and
    // wakes it the instant Cocoa drops an event (resize, input, close) — the
    // interrupt-driven wait, the wayland_window poll(2) precedent. Returns
    // true if an event source was handled within timeout_ms, false on timeout.
    // Does NOT dispatch — the App drains via dispatch() (the seam reports,
    // the App decides). timeout_ms <= 0 is a non-blocking pass.
    bool wait_for_event(int timeout_ms) override;

    // Key input: NSEvent keyDown/keyUp, mapped to the evdev key code the
    // Wayland window passes through (one neutral namespace across backends).
    void set_key_handler(std::function<void(const KeyEvent&)> handler) override;

    // Pointer input: mouseDown/mouseUp with the window-space position
    // (y flipped to the top-left origin the seam's hit-testing expects).
    void set_pointer_handler(
            std::function<void(const PointerEvent&)> handler) override;

    // Pointer motion: mouseMoved/mouseDragged (a tracking area delivers
    // mouseMoved reliably), feeding the tracked pointer position so the
    // mouse-relative glass follows the cursor.
    void set_motion_handler(
            std::function<void(float, float)> handler) override;

    // Close request: the window's delegate answers windowShouldClose with the
    // handler — the title-bar close button, Cmd+Q, or the Dock's quit fire
    // it, and the App's frame loop stops (the difference between a window you
    // can close and a hostage situation).
    void set_close_handler(std::function<void()> handler) override;

private:
    MacOSWindowImpl* impl_;
};

} // namespace diesel

#endif // DIESEL_MACOS_WINDOW_HPP