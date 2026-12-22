#ifndef DIESEL_WINDOW_HPP
#define DIESEL_WINDOW_HPP

#include <diesel/input.hpp>

#include <cstdint>
#include <functional>

namespace diesel {

// The abstract window the App presents to. D3b kept this a thin polymorphic
// base; D4 (windowing) gives it the frame loop's contract: create() maps the
// surface, present() uploads an RGBA buffer, dispatch() drains compositor
// events. The seam stays platform-agnostic — true transparency, measured DPI,
// and fractional scale are the concrete window's concerns (WaylandWindow),
// reached through this interface, never hardcoded into the App.
class Window {
public:
    virtual ~Window() = default;

    // Map/create the window at the given content size. Returns false on
    // failure (no compositor, required global missing, surface refused).
    virtual bool create(int width, int height) = 0;

    // Present an RGBA pixel buffer (width*height*4 bytes, ARGB8888 premul).
    // Returns false if the buffer could not be uploaded/committed.
    virtual bool present(const uint8_t* pixels, int width, int height) = 0;

    // Drain pending compositor events (surface configure, wm_base ping,
    // preferred_scale) so the surface goes live and stays live.
    virtual void dispatch() = 0;

    // The refresh rate of the output this window is on, in Hz — the END USER's
    // runtime value (e.g. 240 for a 240Hz panel), read from the compositor,
    // never hardcoded. 0.0 means unknown (no mode reported, or the platform
    // lacks the concept). The App's frame pacing targets this (capped by any
    // user setting) — the same "read the end user's value, never this box's"
    // law as fractional scaling. Non-pure with a 0.0 default so window fakes
    // are undisturbed.
    virtual float refresh_rate() const { return 0.0f; }

    // The content size the compositor configured for this window (width,
    // height) — the surface size the window should actually render at, measured
    // from the surface's configure event. This is the END USER's window
    // geometry, never hardcoded. Returns false if no size has been configured
    // yet (or the platform lacks the concept), in which case width/height are
    // set to 0. Non-pure with a false default so window fakes are undisturbed —
    // the same pattern as refresh_rate().
    virtual bool content_size(int& width, int& height) const {
        width = 0;
        height = 0;
        return false;
    }

    // D5h-4: the DEVICE PIXEL RATIO — how many physical pixels one logical unit
    // covers on the output this window is on (1.0 = 100%, 1.25 = 125%, ...).
    // content_size() reports the LOGICAL geometry; the App multiplies it by this
    // ratio to render the surface at PHYSICAL resolution, so the compositor
    // displays the buffer 1:1 instead of UPSCALING a low-res one (the blurry-
    // text fix). Measured from the compositor's fractional scale, never
    // hardcoded — the same law as refresh_rate()/content_size(). 1.0 when the
    // platform does not report a scale (a 1:1 display, or no concept of it).
    // Non-pure with a 1.0 default so window fakes are undisturbed.
    virtual float pixel_ratio() const { return 1.0f; }

    // D4o: the idle-wake seam — the INTERRUPT-driven event wait. Block until a
    // platform event (resize, input, expose) arrives, or timeout_ms elapses;
    // returns true if an event was delivered, false on timeout. Each backend
    // fills this in idiomatically — the API shape is platform-neutral (no
    // platform types cross this seam), so it is satisfiable on every target:
    //   Wayland:      poll(wl_display_get_fd) — the kernel blocks the thread
    //                 and wakes it on an event; interrupt-driven, no spin.
    //   Win32:        MsgWaitForMultipleObjects on the HWND message queue —
    //                 the OS wakes the thread on WM_SIZE / input.
    //   macOS:        (second-class for now) a CFRunLoop source / poll on the fd.
    //   Headless/fake: no events — return false (the reactive cv wake carries
    //                 the loop, so fakes are undisturbed).
    // The App's idle path calls this to wake on platform events instead of
    // missing them (D4m's limit: a resize while idle went unnoticed). It is
    // also the logic→render signal path the committed threading architecture
    // (ARCHITECTURE.md) is built on. timeout_ms is in milliseconds; the App
    // derives it from the pacing target, never hardcoded. Non-pure with a false
    // default so window fakes are undisturbed — the refresh_rate()/content_size()
    // pattern.
    virtual bool wait_for_event(int timeout_ms) {
        (void)timeout_ms;
        return false;
    }

    // D5b: register the handler for keyboard input. The window calls it when a
    // key event arrives (Wayland: wl_keyboard.key; Win32: WM_KEYDOWN; ...). The
    // handler is the App's dispatch entry point — it routes the event to the
    // focused component (D5b-4). NON-PURE with a no-op default so window fakes
    // are undisturbed (the refresh_rate()/content_size()/wait_for_event()
    // pattern): a window with no input support — or a test fake — simply never
    // calls the handler, and nothing breaks.
    virtual void set_key_handler(std::function<void(const KeyEvent&)> handler) {
        (void)handler;
    }

    // D5b-2: register the handler for pointer input (button press/release,
    // with window-space position for hit-testing). The window calls it when a
    // pointer event arrives (Wayland: wl_pointer.button; Win32: WM_*BUTTON).
    // NON-PURE with a no-op default — the same pattern as set_key_handler.
    virtual void set_pointer_handler(
            std::function<void(const PointerEvent&)> handler) {
        (void)handler;
    }

    // D5j-5: register the handler for POINTER MOTION (the cursor moved, with
    // window-space position). The window calls it on every motion event
    // (Wayland: wl_pointer.motion; Win32: WM_MOUSEMOVE). This feeds the tracked
    // pointer position (diesel::pointer_position()) so the mouse-relative glass
    // — the Vista shine/glow that follows the cursor relative to each layer —
    // can update. NON-PURE with a no-op default — the same pattern as the other
    // input handlers; a window with no motion support (or a test fake) simply
    // never calls it.
    virtual void set_motion_handler(
            std::function<void(float x, float y)> handler) {
        (void)handler;
    }

    // D5d-1: register the handler for IME text composition. The window calls it
    // when a composition event arrives (Wayland: zwp_text_input_v3.preedit_string
    // / commit_string; a test fake: a queued event). NON-PURE with a no-op
    // default — the same pattern; a window with no text-input support simply never
    // calls the handler.
    virtual void set_text_input_handler(
            std::function<void(const TextInputEvent&)> handler) {
        (void)handler;
    }

    // D5h-3: register the handler for a CLOSE REQUEST. The window calls it when
    // the compositor asks the surface to close (Wayland: xdg_toplevel.close —
    // fired by the title-bar close button, the taskbar's close, or a session
    // logout). The App wires this to request_close() so the frame loop stops and
    // the process can exit — the difference between a window you can close and a
    // hostage situation. NON-PURE with a no-op default — the same pattern as the
    // input handlers; a window with no close concept (a test fake) never calls it.
    virtual void set_close_handler(std::function<void()> handler) {
        (void)handler;
    }
};

} // namespace diesel

#endif // DIESEL_WINDOW_HPP