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
};

} // namespace diesel

#endif // DIESEL_WINDOW_HPP