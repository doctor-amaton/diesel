// D4 — WaylandWindow into diesel::App: the App drives a frame loop that lays
// out its component tree, rasterizes it offscreen, presents the pixels to the
// window, and drains events. Proven HEADLESSLY with a RecordingWindow that
// captures the loop's calls — no real compositor required, so this runs in CI.
//
// RED first: the Window seam has no create/present/dispatch, and App has no
// frame loop (no root_, no render_frame, no bounded run).
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdint>
#include <cstdio>
#include <memory>

// Records every call the frame loop makes to the window.
class RecordingWindow : public diesel::Window {
public:
    bool create(int, int) override { ++creates; return true; }
    bool present(const uint8_t*, int, int) override { ++presents; return true; }
    void dispatch() override { ++dispatches; }

    int creates = 0, presents = 0, dispatches = 0;
};

// A minimal app: one colored component, mounted through the single hook.
class FrameApp : public diesel::App {
public:
    // Explicit ctor — a derived class may call the base's protected injection
    // ctor from its own mem-initializer (the same pattern test_d3_injection uses).
    FrameApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}

    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF0000FFu);
        root_->set_width(64.0f);
        root_->set_height(64.0f);
    }
};

int main() {
    int failures = 0;

    RecordingWindow window;
    diesel::SkiaBackend backend;
    FrameApp app(&window, &backend);

    app.set_content_size(64, 64);
    app.set_max_frames(1); // bounded so the test terminates
    app.run();

    if (window.creates < 1) {
        std::fprintf(stderr, "FAIL: window->create was not called\n");
        ++failures;
    }
    if (window.presents < 1) {
        std::fprintf(stderr,
                     "FAIL: window->present was not called (no frame rendered)\n");
        ++failures;
    }
    if (window.dispatches < 1) {
        std::fprintf(stderr,
                     "FAIL: window->dispatch was not called (events not drained)\n");
        ++failures;
    }
    if (!app.root()) {
        std::fprintf(stderr, "FAIL: App did not retain the mounted root\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_app: PASS (App drove the frame loop: create + "
                    "render + present + dispatch)\n");
    }
    return failures == 0 ? 0 : 1;
}