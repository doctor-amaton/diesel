#if !defined(__linux__)
#include <cstdio>

int main() {
    std::printf("test_d5h_dpi_wayland: SKIP (not Linux — Wayland backend)\n");
    return 0;
}

#else
// D5h-4 — the LIVE proof of the fractional-scale viewport: the resize-loop fix.
//
// The App renders at PHYSICAL resolution (logical x pixel_ratio). Without the
// wp_viewport, the compositor sizes the window from the buffer's pixel count and
// resize-loops: it grows the window to the buffer, the App adopts the grown
// configure, and it compounds (300x150 -> 375x188 -> 469x235, measured). The
// viewport declares the LOGICAL surface size (wp_viewport.set_destination), so
// the compositor sizes the window from that and the configure reports the
// LOGICAL size — stable.
//
// This drives a real WaylandWindow through the frame loop and asserts the
// configure reports the LOGICAL content size (64x64), NOT the physical buffer
// size (64 x fractional scale). That is the resize-loop regression, caught: if
// the viewport ever stops declaring the logical size, the configure grows and
// this test fails. Skips honestly when no compositor is on WAYLAND_DISPLAY
// (headless CI) — the test_d4_app_wayland contract.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/wayland_window.hpp>

#include <cstdio>
#include <cstdlib>
#include <memory>

class DpiWaylandApp : public diesel::App {
public:
    DpiWaylandApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}

    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0x80FF0000u); // semi-transparent red
        root_->set_width(64.0f);
        root_->set_height(64.0f);
    }
};

int main() {
    if (std::getenv("WAYLAND_DISPLAY") == nullptr) {
        std::printf("test_d5h_dpi_wayland: SKIP (no Wayland compositor on "
                    "WAYLAND_DISPLAY)\n");
        return 0;
    }

    int failures = 0;
    diesel::WaylandWindow window;
    diesel::SkiaBackend backend;
    DpiWaylandApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.set_max_frames(10); // enough frames for the configure to land + settle
    app.run();

    // The window must be live: create() ran and the compositor answered with a
    // fractional scale. (On a 1:1 display this is 1.0; the viewport is simply
    // not engaged and the logical == physical, so the assertion below still
    // holds.)
    if (window.fractional_scale() <= 0.0f) {
        std::fprintf(stderr,
                     "FAIL: window not live (fractional scale not measured)\n");
        ++failures;
    }

    // The configure must report the LOGICAL size (64x64). If the viewport is
    // missing or stops declaring the logical surface size, the compositor sizes
    // the window from the physical buffer and the configure grows (the resize
    // loop) — this assertion is what catches that regression.
    int cw = 0;
    int ch = 0;
    if (!window.content_size(cw, ch)) {
        std::fprintf(stderr, "FAIL: no configure arrived after the frame loop\n");
        ++failures;
    } else if (cw != 64 || ch != 64) {
        std::fprintf(stderr,
                     "FAIL: configure reports %dx%d — expected the LOGICAL "
                     "64x64. The window grew past its logical size: the "
                     "viewport is not declaring the logical surface size "
                     "(resize loop).\n",
                     cw, ch);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5h_dpi_wayland: PASS (configure holds the LOGICAL "
                    "64x64 — the viewport stops the resize loop)\n");
    }
    return failures == 0 ? 0 : 1;
}
#endif
