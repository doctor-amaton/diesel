// D5b-4 — the App's input DISPATCH: a pointer event is hit-tested against the
// component tree (in WINDOW space) and routed to the component under the
// cursor. D5b-1/2/3 got the event through the seam; this rung lands the LAST
// D5b piece — the App deciding WHICH component the event belongs to.
//
// Hit-testing mirrors compute_damage's window-space accumulation (D4p-2): a
// component's window-space box is (parent_origin + x/y, + width/height). The
// deepest component containing the point wins; children are checked first (they
// paint on top). Keyboard routing is deliberately NOT here — it needs focus,
// which is D5c. This test is HEADLESS (a fake window + SkiaBackend for the
// frame loop), so it runs in CI.
//
// RED first: Component has no set_on_pointer, and App has no pointer dispatch.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <functional>
#include <memory>

// A fake window that queues one pointer event and delivers it on dispatch().
class InputWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }

    void dispatch() override {
        if (pending_) {
            pending_ = false;
            if (pointer_handler_) {
                pointer_handler_(pending_event_);
            }
        }
    }

    void set_pointer_handler(
            std::function<void(const diesel::PointerEvent&)> handler) override {
        pointer_handler_ = std::move(handler);
    }

    // Queue a pointer event; it is delivered on the next dispatch().
    void queue_pointer(const diesel::PointerEvent& e) {
        pending_event_ = e;
        pending_ = true;
    }

private:
    std::function<void(const diesel::PointerEvent&)> pointer_handler_;
    diesel::PointerEvent pending_event_{};
    bool pending_ = false;
};

// A minimal app: a 64x64 root with a 30x30 "button" pinned at (10,10) — so the
// button occupies window-space (10,10)-(40,40). The button records a click.
class InputApp : public diesel::App {
public:
    InputApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}

    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_width(64.0f);
        root_->set_height(64.0f);

        auto button = std::make_shared<diesel::Component>();
        button->set_width(30.0f);
        button->set_height(30.0f);
        button->set_absolute_position(10.0f, 10.0f);
        button->set_on_pointer([this](const diesel::PointerEvent&) {
            button_clicked_ = true;
        });
        root_->add_child(button);
    }

    bool button_clicked_ = false;
};

int main() {
    int failures = 0;

    // Scenario 1: a click INSIDE the button (20,20) must reach the button.
    {
        InputWindow window;
        diesel::SkiaBackend backend;
        InputApp app(&window, &backend);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        window.queue_pointer({20.0f, 20.0f, 0, true});
        app.run();
        if (!app.button_clicked_) {
            std::fprintf(stderr,
                         "FAIL: a click at (20,20) INSIDE the button did not "
                         "reach the button's handler — hit-testing missed it\n");
            ++failures;
        }
    }

    // Scenario 2: a click OUTSIDE the button (50,50 — inside the root, but past
    // the button) must NOT reach the button. This pins that the hit-test is
    // SELECTIVE, not "fire every handler".
    {
        InputWindow window;
        diesel::SkiaBackend backend;
        InputApp app(&window, &backend);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        window.queue_pointer({50.0f, 50.0f, 0, true});
        app.run();
        if (app.button_clicked_) {
            std::fprintf(stderr,
                         "FAIL: a click at (50,50) OUTSIDE the button wrongly "
                         "reached it — the hit-test is not selective\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d5b_dispatch: PASS (a pointer event is hit-tested in "
                    "window space and routed to the component under the "
                    "cursor; clicks outside it do not fire it)\n");
    }
    return failures == 0 ? 0 : 1;
}