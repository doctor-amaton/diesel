#ifndef DIESEL_WINDOW_HPP
#define DIESEL_WINDOW_HPP

#include <cstdint>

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
};

} // namespace diesel

#endif // DIESEL_WINDOW_HPP