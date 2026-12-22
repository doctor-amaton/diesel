// D4 — monitor-rate vsync: the frame pacing targets the END USER's probed
// monitor refresh rate, never a hardcoded constant — the same "read the end
// user's value, never this box's" law as fractional scaling. And it is
// CONFIGURABLE: a battery-saver can cap the rate below the panel's.
//
// The pacing target = min(probed refresh, user cap), falling back to a sane
// conservative default when the refresh can't be probed (headless / fake
// window). This test proves the POLICY headlessly with a fake window that
// reports a known refresh; the LIVE probe (WaylandWindow::refresh_rate read
// from wl_output.mode) is asserted in test_d4_window against a real compositor.
//
// RED first: the Window seam has no refresh_rate(), and the App has no
// set_max_frame_rate()/target_frame_rate() — the frame-rate policy does not
// exist yet, so the fake's `override` and the App calls all fail to compile.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <memory>

// A fake window reporting a known refresh rate — the "end user's value."
class RefreshWindow : public diesel::Window {
public:
    explicit RefreshWindow(float hz) : hz_(hz) {}
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}
    float refresh_rate() const override { return hz_; }

private:
    float hz_;
};

// A minimal app; we only query its computed pacing target, never run it.
class PacingApp : public diesel::App {
public:
    PacingApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_width(64.0f);
        root_->set_height(64.0f);
    }
};

int main() {
    int failures = 0;
    diesel::SkiaBackend backend;

    // 1. No cap: the target IS the probed refresh — not a hardcoded 60/240.
    {
        RefreshWindow window(144.0f);
        PacingApp app(&window, &backend);
        const float target = app.target_frame_rate();
        if (target != 144.0f) {
            std::fprintf(stderr,
                         "FAIL: no cap -> target should be the probed 144 Hz, "
                         "got %.1f\n",
                         target);
            ++failures;
        }
    }

    // 2. Cap BELOW the refresh: the battery-saver cap wins.
    {
        RefreshWindow window(144.0f);
        PacingApp app(&window, &backend);
        app.set_max_frame_rate(30.0f);
        const float target = app.target_frame_rate();
        if (target != 30.0f) {
            std::fprintf(stderr,
                         "FAIL: cap 30 should win over refresh 144, got %.1f\n",
                         target);
            ++failures;
        }
    }

    // 3. Cap ABOVE the refresh: the panel wins (never exceed the monitor).
    {
        RefreshWindow window(144.0f);
        PacingApp app(&window, &backend);
        app.set_max_frame_rate(300.0f);
        const float target = app.target_frame_rate();
        if (target != 144.0f) {
            std::fprintf(stderr,
                         "FAIL: refresh 144 should win over cap 300, got %.1f\n",
                         target);
            ++failures;
        }
    }

    // 4. Unknown refresh, no cap: a sane positive default — NOT 240 (we do not
    //    marry this box's panel) and not zero (the loop must still pace).
    {
        RefreshWindow window(0.0f); // unprobeable
        PacingApp app(&window, &backend);
        const float target = app.target_frame_rate();
        if (target <= 0.0f || target == 240.0f) {
            std::fprintf(stderr,
                         "FAIL: unknown refresh should fall back to a sane "
                         "positive default, not 240 (got %.1f)\n",
                         target);
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_vsync: PASS (frame pacing targets the probed "
                    "refresh, configurable cap honored, sane default when "
                    "unknown — never hardcoded)\n");
    }
    return failures == 0 ? 0 : 1;
}