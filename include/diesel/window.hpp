#ifndef DIESEL_WINDOW_HPP
#define DIESEL_WINDOW_HPP

namespace diesel {

// D3b seam: the abstract window the App presents to. D4 (windowing) supplies
// the real implementation — hand-rolled Wayland/Win32/macOS, true transparency,
// measured DPI. D3b keeps this a thin polymorphic base so the App depends on
// the abstraction, not a concrete window: it stays renderer/window-agnostic and
// headless-testable. The real interface (present/resize/close, transparency,
// DPI) lands in D4.
class Window {
public:
    virtual ~Window() = default;
};

} // namespace diesel

#endif // DIESEL_WINDOW_HPP