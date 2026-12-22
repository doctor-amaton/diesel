// D4 frame loop — Scheduler-driven pacing (vsync). The App's frame loop must
// delegate pacing to the injected Scheduler (wait_for_next_frame) rather than
// sleeping on its own clock. Proven HEADLESSLY: a RecordingScheduler counts the
// pace calls, one per rendered frame. No compositor, no real display — this
// runs in CI. (A real Wayland-backed Scheduler that waits on wl_surface.frame
// is a later refinement; this rung proves the App hands pacing to the seam.)
//
// RED first, two ways:
//   1. COMPILE — the Scheduler seam is bare (no wait_for_next_frame), so the
//      RecordingScheduler's `override` has nothing to override.
//   2. RUNTIME — even with the method present, App::run() paces with sleep_for
//      and never consults the Scheduler, so the pace count would be 0.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/scheduler.hpp>
#include <diesel/window.hpp>

#include <cstdint>
#include <cstdio>
#include <memory>

// Counts the pace calls the frame loop makes to the Scheduler.
class RecordingScheduler : public diesel::Scheduler {
public:
    void wait_for_next_frame() override { ++waits; }
    int waits = 0;
};

// Records window calls so pacing can be tied to rendered frames.
class RecordingWindow : public diesel::Window {
public:
    bool create(int, int) override { ++creates; return true; }
    bool present(const uint8_t*, int, int) override { ++presents; return true; }
    void dispatch() override { ++dispatches; }
    int creates = 0, presents = 0, dispatches = 0;
};

class FrameApp : public diesel::App {
public:
    FrameApp(diesel::Window* w, diesel::Backend* b, diesel::Scheduler* s)
        : App(w, b, s) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF0000FFu);
        root_->set_width(64.0f);
        root_->set_height(64.0f);
        // D4h: the loop is now work-driven (renders only when dirty/animating),
        // so a static dirty tree would render ONCE and then idle — the pacing
        // contract ("one pace call per rendered frame") could not be observed
        // across frames. Mark the component ANIMATING (as a real app with a
        // continuous shader effect would be) so the loop renders every frame and
        // pacing is genuinely exercised. The test's intent is unchanged: the App
        // must delegate pacing to the Scheduler, not sleep on its own.
        root_->set_animating(true);
    }
};

int main() {
    int failures = 0;

    RecordingWindow window;
    diesel::SkiaBackend backend;
    RecordingScheduler scheduler;
    FrameApp app(&window, &backend, &scheduler);

    app.set_content_size(64, 64);
    app.set_max_frames(3); // 3 frames -> 3 pace calls
    app.run();

    if (window.presents != 3) {
        std::fprintf(stderr, "FAIL: rendered %d frames, expected 3\n",
                     window.presents);
        ++failures;
    }
    // The contract: the App paces once per rendered frame THROUGH the Scheduler.
    if (scheduler.waits != window.presents) {
        std::fprintf(stderr,
                     "FAIL: Scheduler paced %d times for %d rendered frames — "
                     "the App must delegate pacing to the Scheduler, not sleep "
                     "on its own\n",
                     scheduler.waits, window.presents);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_pacing: PASS (App delegated frame pacing to the "
                    "Scheduler: %d frames -> %d wait_for_next_frame calls)\n",
                    window.presents, scheduler.waits);
    }
    return failures == 0 ? 0 : 1;
}