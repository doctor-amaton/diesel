// D3b — the injectable shell: diesel::App accepts a Window, Renderer, and
// Scheduler by constructor injection. Window/Scheduler are thin abstract seams
// (D4 supplies the real windowing); this test injects fakes and asserts the
// accessors hand back exactly what was injected. The App stays headless-
// testable — no real window required.
//
// RED first: diesel/window.hpp and diesel/scheduler.hpp do not exist, and App
// has no injection constructor.
#include <diesel/app.hpp>
#include <diesel/renderer.hpp>
#include <diesel/scheduler.hpp>
#include <diesel/window.hpp>

#include <cstdio>

// Fake seams — concrete stand-ins until D4 builds real windowing. The Window
// seam grew its frame-loop contract (create/present/dispatch) in D4; the fake
// satisfies it with no-ops so this injection test stays headless.
class FakeWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}
};
class FakeScheduler : public diesel::Scheduler {
public:
    void wait_for_next_frame() override {} // this test never runs the loop
};

class InjectedApp : public diesel::App {
public:
    InjectedApp(diesel::Window* w, diesel::Renderer* r, diesel::Scheduler* s)
        : App(w, r, s) {}
    void mount_view() override {}
};

int main() {
    int failures = 0;

    FakeWindow window;
    diesel::Renderer renderer;
    FakeScheduler scheduler;

    InjectedApp app(&window, &renderer, &scheduler);

    if (app.window() != &window) {
        std::fprintf(stderr, "FAIL: window() != injected window\n");
        ++failures;
    }
    if (app.renderer() != &renderer) {
        std::fprintf(stderr, "FAIL: renderer() != injected renderer\n");
        ++failures;
    }
    if (app.scheduler() != &scheduler) {
        std::fprintf(stderr, "FAIL: scheduler() != injected scheduler\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d3_injection: PASS (window/renderer/scheduler injectable)\n");
    }
    return failures == 0 ? 0 : 1;
}