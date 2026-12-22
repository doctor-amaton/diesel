// D4h — the event-driven frame loop: render ONLY when there is work, and idle
// gracefully when there is not. This is the rendering-model ruling made real:
//   - a DIRTY tree renders its dirty frame, then the loop idles (no wasted
//     repaints of an unchanged tree);
//   - a CLEAN tree renders NOTHING (graceful idle — wait, don't spin).
// The current loop renders the whole tree every frame unconditionally, so both
// assertions below fail until the loop becomes work-driven.
//
// RED first (runtime, not compile): the current App::run() renders every frame,
// so a dirty tree over 3 frames presents 3 times (not 1) and a clean tree over
// 2 frames presents 2 times (not 0).
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdint>
#include <cstdio>
#include <memory>

// Counts presents so we can tell work-driven idling from wasted rendering.
class RecordingWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { ++presents; return true; }
    void dispatch() override {}
    int presents = 0;
};

// A tree that starts DIRTY (fresh components are dirty). The work-driven loop
// must render it once (the dirty frame), then idle — not repaint it every frame.
class DirtyApp : public diesel::App {
public:
    DirtyApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF0000FFu);
        root_->set_width(64.0f);
        root_->set_height(64.0f);
        // fresh = dirty on purpose; we do NOT clear it here.
    }
};

// A tree that starts CLEAN. The work-driven loop must render nothing — this is
// the graceful idle: no work, no frames.
class CleanApp : public diesel::App {
public:
    CleanApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF0000FFu);
        root_->set_width(64.0f);
        root_->set_height(64.0f);
        root_->clear_dirty(); // start clean: nothing to render
    }
};

int main() {
    int failures = 0;

    // 1. Dirty tree over 3 frames: render ONCE (the dirty frame), then idle.
    {
        RecordingWindow window;
        diesel::SkiaBackend backend;
        DirtyApp app(&window, &backend);
        app.set_content_size(64, 64);
        app.set_max_frames(3);
        app.run();
        if (window.presents != 1) {
            std::fprintf(stderr,
                         "FAIL: dirty tree presented %d frames over 3; the "
                         "work-driven loop must render only the dirty frame (1) "
                         "then idle, not repaint an unchanged tree\n",
                         window.presents);
            ++failures;
        }
    }

    // 2. Clean tree over 2 frames: render NOTHING (graceful idle).
    {
        RecordingWindow window;
        diesel::SkiaBackend backend;
        CleanApp app(&window, &backend);
        app.set_content_size(64, 64);
        app.set_max_frames(2);
        app.run();
        if (window.presents != 0) {
            std::fprintf(stderr,
                         "FAIL: clean tree presented %d frames; the work-driven "
                         "loop must idle gracefully (0) when there is no work\n",
                         window.presents);
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_eventloop: PASS (work-driven loop: dirty tree "
                    "rendered once then idled; clean tree rendered nothing)\n");
    }
    return failures == 0 ? 0 : 1;
}