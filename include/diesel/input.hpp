#ifndef DIESEL_INPUT_HPP
#define DIESEL_INPUT_HPP

namespace diesel {

// D5b: backend-agnostic INPUT events. The Window seam carries these; no
// platform types cross it — the same law as Rect/Transform. The Wayland window
// maps wl_keyboard events into these; a future Win32/macOS window maps its own
// (WM_KEYDOWN, NSEvent, ...). Each event type lands when a failing test demands
// it (schema-sprawl law: no speculative fields).

// A key event. `key` is a BACKEND-NEUTRAL key code — each backend maps the
// platform's key to it, so the seam never sees a platform-specific key code
// (a Wayland key code or a Win32 VK_ means nothing to the other). `pressed` is
// true for a press, false for a release.
struct KeyEvent {
    int key;
    bool pressed;
};

} // namespace diesel

#endif // DIESEL_INPUT_HPP