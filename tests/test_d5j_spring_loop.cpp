// D5j-1 — the press-spring WIRED into the frame loop: the AnimationRegistry
// seam's first user. The Component's spring (test_d5j_press_spring) is a stored
// value until something ADVANCES it each frame. This test proves the App's loop
// ticks it: a button pressed + released at mount springs back over REAL time
// and COMPLETES (press_amount 0, no longer animating) — after which the tree
// can idle (the graceful-idle law holds for a finished animation).
//
// RED first (runtime, not compile): the loop does not yet tick animations, so
// the spring never advances — press_amount stays 1 and the component animates
// forever (has_work() never goes false from the spring).
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdint>
#include <cstdio>
#include <memory>

// Counts presents so we can see the spring actually rendered frames.
class RecordingWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { ++presents; return true; }
    void dispatch() override {}
    int presents = 0;
};

// A button pressed + released at mount: the spring-back must run on the frame
// loop's clock and complete.
class SpringApp : public diesel::App {
public:
    SpringApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF3366CCu);
        root_->set_width(64.0f);
        root_->set_height(40.0f);
        root_->press();
        root_->release(); // the spring-back begins
    }
};

int main() {
    int failures = 0;
    RecordingWindow window;
    diesel::SkiaBackend backend;
    SpringApp app(&window, &backend);
    app.set_content_size(64, 64);
    // 60 frames at the 60Hz fallback pacing is >= 1s of real time — far more
    // than the 0.35s spring needs. The shader clock is real elapsed time, so
    // the spring completes as long as the loop outlives it.
    app.set_max_frames(60);
    app.run();

    // The spring must have ADVANCED via the loop's tick and COMPLETED.
    if (app.root()->press_amount() != 0.0f) {
        std::fprintf(stderr,
                     "FAIL: the spring never advanced — press_amount is %f, "
                     "expected 0 (the loop must tick animations each frame)\n",
                     app.root()->press_amount());
        ++failures;
    }
    if (app.root()->is_animating()) {
        std::fprintf(stderr,
                     "FAIL: a completed spring should stop animating (the loop "
                     "must clear it so the tree can idle)\n");
        ++failures;
    }
    // The spring is a continuous animation: it must have presented more than
    // the single dirty frame (it rendered across its flight).
    if (window.presents < 2) {
        std::fprintf(stderr,
                     "FAIL: the spring presented %d frames; a continuous "
                     "animation must render across its flight, not one frame\n",
                     window.presents);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5j_spring_loop: PASS (the frame loop ticks the "
                    "press-spring; it advances, completes, and renders its "
                    "flight across %d frames)\n",
                    window.presents);
    }
    return failures == 0 ? 0 : 1;
}