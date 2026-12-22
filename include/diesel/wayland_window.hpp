#ifndef DIESEL_WAYLAND_WINDOW_HPP
#define DIESEL_WAYLAND_WINDOW_HPP

#include <diesel/window.hpp>

#include <cstdint>

namespace diesel {

// Pimpl at namespace scope (not nested) so the Wayland protocol callbacks —
// plain C functions that receive `void* data` — can legally name the type. A
// private nested class would be inaccessible to them. Only a forward
// declaration is exposed here; the full definition lives in the .cpp, so this
// header stays free of wayland includes.
struct WaylandWindowImpl;

// D4: the hand-rolled Wayland window — diesel's first real display. Implements
// the Window seam. Connects to a Wayland compositor, creates an xdg-toplevel
// surface backed by a transparent ARGB8888 wl_shm buffer, MEASURES DPI from
// wl_output (never hardcoded), and presents offscreen Skia-rendered pixels.
//
// All Wayland state hides behind the pimpl so this public header stays free of
// wayland headers — consumers of diesel don't inherit the platform coupling.
class WaylandWindow : public Window {
public:
    WaylandWindow();
    ~WaylandWindow() override;

    WaylandWindow(const WaylandWindow&) = delete;
    WaylandWindow& operator=(const WaylandWindow&) = delete;

    // Connect to the compositor and create the xdg-toplevel window. Returns
    // false on failure (no compositor, or a required global is missing).
    bool create(int width, int height) override;

    // Present an RGBA pixel buffer (width*height*4 bytes, ARGB8888 premul —
    // the compositor's offscreen surface read back). Uploads to a wl_shm
    // buffer and commits it.
    bool present(const uint8_t* pixels, int width, int height) override;

    // Drain pending Wayland events (surface configure, wm_base ping) so the
    // surface goes live. Call after create/present and each frame.
    void dispatch() override;

    // DPI measured from wl_output's physical size (mm) and current mode (px).
    // 0 if the compositor did not report a physical size.
    float dpi() const;

    // The wl_shm buffer format in use. WL_SHM_FORMAT_ARGB8888 carries
    // per-pixel alpha — the transparency contract, asserted not assumed.
    uint32_t buffer_format() const;

    // Fractional scale measured from wp_fractional_scale_v1 — the compositor's
    // preferred scale, the numerator of a fraction with denominator 120 (125% =
    // 150/120). This is the END USER's runtime setting, never hardcoded. 0 if
    // the compositor did not report one or lacks the protocol.
    float fractional_scale() const;

    // Refresh rate measured from wl_output's current mode — the END USER's
    // panel rate in Hz (240 for a 240Hz monitor), never hardcoded. 0 if the
    // compositor did not report a mode. The App's frame pacing targets this.
    float refresh_rate() const override;

    // Content size measured from xdg_toplevel's configure event — the surface
    // size the compositor gave the window. Returns false if no configure has
    // arrived yet (or it reported a non-positive size). The App renders at this
    // size; a change here is a RESIZE event. NOTE: configure reports the
    // LOGICAL size; pixel_ratio() carries the device scale to reach physical.
    bool content_size(int& width, int& height) const override;

    // D5h-4: the device pixel ratio — the compositor's fractional scale
    // (wp_fractional_scale_v1.preferred_scale / 120), which is the SAME measured
    // value fractional_scale() reports. 1.0 when the compositor reports no scale
    // (a 1:1 display or no fractional-scale protocol). The App multiplies the
    // logical content size by this to render at PHYSICAL resolution.
    float pixel_ratio() const override;

    // D4o: the idle-wake, Wayland-idiomatic. Blocks on the wl_display fd via
    // poll(2) — the kernel puts the thread to sleep and INTERRUPTS it the instant
    // the compositor drops events on the fd (no spin, no busy-wait). Returns true
    // if the fd is readable (events pending) within timeout_ms, false on timeout.
    // This does NOT dispatch — the App calls dispatch() to drain. timeout_ms < 0
    // would block indefinitely; the App passes 0 for a non-blocking idle drain.
    bool wait_for_event(int timeout_ms) override;

    // D5b: register the handler for keyboard input (the Window seam's virtual,
    // overridden here to STORE the handler in the Impl — the wl_keyboard listener
    // invokes it when a key event arrives from the compositor).
    void set_key_handler(std::function<void(const KeyEvent&)> handler) override;

    // D5b: register the handler for pointer input (button press/release). The
    // wl_pointer listener invokes it.
    void set_pointer_handler(
            std::function<void(const PointerEvent&)> handler) override;

    // D5j-5: register the handler for pointer motion. The wl_pointer.motion
    // listener invokes it with the surface-local position, feeding the tracked
    // pointer position so the mouse-relative glass follows the cursor.
    void set_motion_handler(
            std::function<void(float, float)> handler) override;

    // D5b: whether the real input path is bound — true once wl_seat is bound AND
    // BOTH wl_keyboard and wl_pointer were created (their listeners attached in
    // the same code path). This is the STRUCTURAL proof that compositor input can
    // reach the seam; a client cannot inject events, so this is the honest,
    // testable contract (see test_d5b_wayland_input).
    bool input_bound() const;

    // D5d-2: register the handler for IME text composition (the Window seam's
    // virtual, overridden here to STORE the handler in the Impl — the
    // zwp_text_input_v3 listeners invoke it when a composition event arrives).
    void set_text_input_handler(
            std::function<void(const TextInputEvent&)> handler) override;

    // D5h-3: register the handler for a CLOSE REQUEST (the Window seam's
    // virtual, overridden here to STORE the handler in the Impl — the
    // xdg_toplevel.close listener invokes it when the compositor asks to close).
    void set_close_handler(std::function<void()> handler) override;

    // D5d-2: whether the IME path is bound — true once
    // zwp_text_input_manager_v3 is bound AND a zwp_text_input_v3 object was
    // created for the seat (its 9-slot listener attached in the same code
    // path). The STRUCTURAL proof that compositor IME input can reach the seam
    // (see test_d5d_ime_wayland).
    bool text_input_bound() const;

    // D5d-2: whether the compositor OFFERS the IME protocol — true once
    // zwp_text_input_manager_v3 is bound. Distinct from text_input_bound():
    // the protocol is optional, so a compositor without the manager can never
    // bind a text-input object (the structural test skips there, honestly).
    bool text_input_supported() const;

private:
    WaylandWindowImpl* impl_;
};

} // namespace diesel

#endif // DIESEL_WAYLAND_WINDOW_HPP