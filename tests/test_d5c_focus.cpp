// D5c-1 — FOCUS + keyboard routing: a key event reaches the FOCUSED component's
// handler. D5b got keyboard events through the seam and dispatched POINTER
// events to components; this rung lands the keyboard half — the App tracks a
// focused component and routes key events to it. Tab-indexing / traversal is
// D5c-2; this is the foundation it rides on.
//
// HEADLESS (a fake window + SkiaBackend for the frame loop), so it runs in CI.
//
// RED first: Component has no set_on_key, App has no focus()/dispatch_key.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <functional>
#include <memory>

// A fake window that queues one key event and delivers it on dispatch().
class KeyWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }

    void dispatch() override {
        if (pending_) {
            pending_ = false;
            if (key_handler_) {
                key_handler_(pending_event_);
            }
        }
    }

    void set_key_handler(
            std::function<void(const diesel::KeyEvent&)> handler) override {
        key_handler_ = std::move(handler);
    }

    void queue_key(const diesel::KeyEvent& e) {
        pending_event_ = e;
        pending_ = true;
    }

private:
    std::function<void(const diesel::KeyEvent&)> key_handler_;
    diesel::KeyEvent pending_event_{};
    bool pending_ = false;
};

// A minimal app: a 64x64 root with a "text field" component that records keys.
// mount_view() FOCUSES the field, so a delivered key event must reach it.
class FocusApp : public diesel::App {
public:
    FocusApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}

    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_width(64.0f);
        root_->set_height(64.0f);

        auto field = std::make_shared<diesel::Component>();
        field->set_width(64.0f);
        field->set_height(30.0f);
        field->set_on_key([this](const diesel::KeyEvent& e) {
            last_key_ = e.key;
            last_pressed_ = e.pressed;
            key_count_++;
        });
        root_->add_child(field);

        focus(field); // D5c-1: the field is the focused component
    }

    int last_key_ = -1;
    bool last_pressed_ = false;
    int key_count_ = 0;
};

int main() {
    int failures = 0;

    // A key PRESS reaches the focused component.
    {
        KeyWindow window;
        diesel::SkiaBackend backend;
        FocusApp app(&window, &backend);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        window.queue_key({65, true}); // key code 65, pressed
        app.run();
        if (app.key_count_ != 1 || app.last_key_ != 65 || !app.last_pressed_) {
            std::fprintf(stderr,
                         "FAIL: a key press did not reach the focused component "
                         "(count=%d key=%d pressed=%d)\n",
                         app.key_count_, app.last_key_,
                         static_cast<int>(app.last_pressed_));
            ++failures;
        }
    }

    // A key RELEASE also reaches it, with pressed=false — the seam carries the
    // state, and so does the routing.
    {
        KeyWindow window;
        diesel::SkiaBackend backend;
        FocusApp app(&window, &backend);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        window.queue_key({66, false}); // key code 66, released
        app.run();
        if (app.key_count_ != 1 || app.last_key_ != 66 || app.last_pressed_) {
            std::fprintf(stderr,
                         "FAIL: a key release did not reach the focused "
                         "component (count=%d key=%d pressed=%d)\n",
                         app.key_count_, app.last_key_,
                         static_cast<int>(app.last_pressed_));
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d5c_focus: PASS (a key event is routed to the focused "
                    "component's handler — press AND release carry their "
                    "state)\n");
    }
    return failures == 0 ? 0 : 1;
}