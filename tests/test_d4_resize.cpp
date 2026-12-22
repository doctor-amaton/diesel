// D4m-2 — the App acts on a RESIZE: the window's configured size (from the
// compositor's configure event) is the RENDERING AUTHORITY. When the window
// reports a size, the App renders at THAT size — overriding set_content_size —
// and a size change re-layouts + full-repaints at the new size (the fresh
// surface path from D4l-3a does the heavy lifting).
//
// Proof via a fake window that reports a configurable size and records the size
// it was presented at:
//   frame 1: window reports (64,64), set_content_size says (32,32) -> the App
//            renders at 64x64 (the WINDOW wins, not set_content_size);
//   frame 2: window now reports (128,128) -> the App renders at 128x128 (the
//            resize is picked up).
//
// RED first: the App renders at content_width_/content_height_ (set_content_size
// = 32x32) and never reads window->content_size(), so frame 1 presents 32x32
// (not 64x64) and frame 2 presents 32x32 (not 128x128).
#include <diesel/app.hpp>
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

// A fake window that REPORTS a configurable content size (the way a real
// WaylandWindow reports its configured size) and RECORDS the size it is
// presented at, so the test can assert the App rendered at the window's size.
class ResizingWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int w, int h) override {
        last_w = w;
        last_h = h;
        ++present_calls;
        return true;
    }
    void dispatch() override {}
    bool content_size(int& w, int& h) const override {
        w = reported_w;
        h = reported_h;
        return true;
    }

    // What the window reports as its configured size (the "compositor" side).
    int reported_w = 64;
    int reported_h = 64;

    // What the App actually presented.
    int last_w = 0;
    int last_h = 0;
    int present_calls = 0;
};

// A minimal App: a green 100%-of-root backdrop. Exposes render_frame so the
// test drives frames directly.
class ResizeApp : public diesel::App {
public:
    ResizeApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF00FF00u); // green backdrop
        // The test asserts the size the App PRESENTS at (the window's
        // configured size), which is independent of the root's own bounds — the
        // root is laid out by render_frame's layout(w, h) each frame.
    }
    bool render_one_frame() { return render_frame(); }
};

} // namespace

int main() {
    int failures = 0;

    ResizingWindow window;
    diesel::SkiaBackend backend;
    ResizeApp app(&window, &backend);

    // set_content_size says 32x32, but the window reports 64x64. The WINDOW is
    // the authority — the App must render at 64x64.
    app.set_content_size(32, 32);
    app.mount_view();

    // ---- Frame 1: window reports (64,64) -> render at 64x64. ----
    if (!app.render_one_frame()) {
        std::fprintf(stderr, "FAIL: frame 1 did not render\n");
        ++failures;
    }
    if (window.present_calls != 1) {
        std::fprintf(stderr, "FAIL: frame 1 made %d present calls, expected 1\n",
                     window.present_calls);
        ++failures;
    }
    if (window.last_w != 64 || window.last_h != 64) {
        std::fprintf(stderr,
                     "FAIL: frame 1 presented %dx%d — the App must render at "
                     "the WINDOW's configured size (64x64), not "
                     "set_content_size's 32x32\n",
                     window.last_w, window.last_h);
        ++failures;
    }

    // ---- Frame 2: the window now reports (128,128) -> render at 128x128. ----
    window.reported_w = 128;
    window.reported_h = 128;
    if (!app.render_one_frame()) {
        std::fprintf(stderr, "FAIL: frame 2 did not render\n");
        ++failures;
    }
    if (window.last_w != 128 || window.last_h != 128) {
        std::fprintf(stderr,
                     "FAIL: frame 2 presented %dx%d — the resize (window now "
                     "reports 128x128) was not picked up\n",
                     window.last_w, window.last_h);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_resize: PASS (the window's configured size is the "
                    "rendering authority: 64x64 over set_content_size's 32x32, "
                    "then 128x128 after the resize)\n");
    }
    return failures == 0 ? 0 : 1;
}