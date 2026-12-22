// D4o — the idle-wake: the frame loop wakes on a PLATFORM EVENT (a resize) and
// adopts the window's new size. This closes D4m's honest limit — a resize while
// the loop is IDLE went unnoticed (the configure sat undispatched in the queue
// until the loop woke, because render_frame only runs when has_work()). Now the
// idle path drains platform events through the Window::wait_for_event seam:
//   - on a real backend it is the INTERRUPT-driven wait (Wayland: poll the
//     display fd; Win32: MsgWaitForMultipleObjects) — the kernel/OS blocks the
//     thread and wakes it on an event, no spin;
//   - on a headless fake it is a no-op (returns false), so the reactive cv wake
//     (D4h-2) still carries the loop.
// A delivered event is dispatched and marks the tree dirty, so the next frame
// re-layouts + re-renders at the window's (authoritative) size.
//
// This is also the FOUNDATION of the committed threading architecture (see
// ARCHITECTURE.md): the event-wake is the logic→render signal path the two-thread
// model is built on.
//
// RED first: diesel::Window has no wait_for_event, so this test fails to compile
// — the event-wake seam does not exist yet.
#include <diesel/app.hpp>
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdint>
#include <cstdio>
#include <memory>

namespace {

// A fake window carrying a PENDING platform event and a configurable content
// size. wait_for_event reports the pending event once (then clears it);
// content_size reports the new size once a resize has been raised. This mirrors
// how a real WaylandWindow reports its configured size after a configure event.
class IdleWakeWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int w, int h) override {
        last_w = w;
        last_h = h;
        ++presents;
        return true;
    }
    void dispatch() override {}

    // D4o: the event-wake seam. Reports a pending platform event once.
    bool wait_for_event(int) override {
        if (event_pending_) {
            event_pending_ = false;
            return true;
        }
        return false;
    }

    bool content_size(int& w, int& h) const override {
        if (has_size_) {
            w = new_w;
            h = new_h;
            return true;
        }
        return false;
    }

    // Test hook: raise a resize event carrying a new size.
    void raise_resize(int w, int h) {
        new_w = w;
        new_h = h;
        has_size_ = true;
        event_pending_ = true;
    }

    int presents = 0;
    int last_w = 0;
    int last_h = 0;

private:
    bool event_pending_ = false;
    bool has_size_ = false;
    int new_w = 0;
    int new_h = 0;
};

// A minimal App: a blue backdrop that starts CLEAN, so the loop idles (renders
// nothing) until woken by the pending resize event.
class IdleWakeApp : public diesel::App {
public:
    IdleWakeApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF0000FFu); // blue backdrop
        root_->clear_dirty();          // clean: the loop will idle, rendering nothing
    }
};

} // namespace

int main() {
    int failures = 0;

    IdleWakeWindow window;
    diesel::SkiaBackend backend;
    IdleWakeApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.set_max_frames(6); // bounded; idle iterations are ~16ms each

    // A resize event is pending BEFORE the loop starts. The idle loop must
    // notice it, adopt the new size (128x128 — the window is the authority),
    // and render at it.
    window.raise_resize(128, 128);

    app.run();

    // The loop woke on the pending resize and rendered at least once.
    if (window.presents < 1) {
        std::fprintf(stderr,
                     "FAIL: the idle loop never woke on the pending resize — "
                     "presents=%d (expected >=1). D4m's limit: a resize while "
                     "idle is not noticed.\n",
                     window.presents);
        ++failures;
    }
    // The resize was ADOPTED: the present is at the window's new size, not the
    // set_content_size 64x64.
    if (window.last_w != 128 || window.last_h != 128) {
        std::fprintf(stderr,
                     "FAIL: presented %dx%d — the idle wake did not adopt the "
                     "window's resized size (128x128)\n",
                     window.last_w, window.last_h);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_idlewake: PASS (the idle loop woke on a pending "
                    "resize event and rendered at the window's new size "
                    "128x128)\n");
    }
    return failures == 0 ? 0 : 1;
}