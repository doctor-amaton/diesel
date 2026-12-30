#if !defined(__linux__)
#include <cstdio>

int main() {
    std::printf("test_d4_app_wayland: SKIP (not Linux — Wayland backend)\n");
    return 0;
}

#else
// D4 — the real integration: a LIVE WaylandWindow driven by diesel::App's
// frame loop. This is the milestone's literal proof — "WaylandWindow into
// diesel::App" — not a fake. It needs a compositor, so it skips honestly when
// WAYLAND_DISPLAY is unset (headless CI), exactly like test_d4_window.
//
// App::run() mounts the view, creates the window, and renders a bounded frame
// (present + dispatch). After run(), the window must be live: create() measured
// the fractional scale, proving the App drove a real window end to end.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/wayland_window.hpp>

#include <cstdio>
#include <cstdlib>
#include <memory>

class WaylandApp : public diesel::App {
public:
    WaylandApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}

    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0x80FF0000u); // semi-transparent red
        root_->set_width(64.0f);
        root_->set_height(64.0f);
    }
};

int main() {
    if (std::getenv("WAYLAND_DISPLAY") == nullptr) {
        std::printf("test_d4_app_wayland: SKIP (no Wayland compositor on "
                    "WAYLAND_DISPLAY)\n");
        return 0;
    }

    int failures = 0;
    diesel::WaylandWindow window;
    diesel::SkiaBackend backend;
    WaylandApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.set_max_frames(1); // one frame, then done
    app.run();

    if (!app.root()) {
        std::fprintf(stderr, "FAIL: App did not mount the view\n");
        ++failures;
    }
    // The window is live iff create() ran and the compositor answered: the
    // fractional scale was measured (> 0). That proves the App drove a real
    // WaylandWindow through the frame loop, not a stand-in.
    if (window.fractional_scale() <= 0.0f) {
        std::fprintf(stderr,
                     "FAIL: window not live after run() (fractional scale "
                     "not measured)\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_app_wayland: PASS (App drove a real WaylandWindow "
                    "through the frame loop)\n");
    }
    return failures == 0 ? 0 : 1;
}
#endif
