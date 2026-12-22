// D5b-1 — the input seam: a keyboard event reaches a registered handler. RED:
// diesel::KeyEvent does not exist and Window has no set_key_handler, so this
// file does not compile until the seam lands.
//
// This rung pins the BACKEND-AGNOSTIC seam the whole input path rides on — the
// same law as Rect/Transform: the seam carries diesel's OWN event types, no
// platform types cross it. The real Wayland binding (wl_seat → wl_keyboard) is
// D5b-3 (a live test, skips without a compositor); here a FAKE window proves
// the contract: register a handler, deliver a key event, the handler sees it.
#include <diesel/input.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <functional>

namespace {

// A fake window that delivers a simulated key event through the seam.
class FakeWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}

    void set_key_handler(
            std::function<void(const diesel::KeyEvent&)> handler) override {
        key_handler_ = std::move(handler);
    }

    // Simulate the compositor delivering a key event.
    void simulate_key(int key, bool pressed) {
        if (key_handler_) {
            key_handler_(diesel::KeyEvent{key, pressed});
        }
    }

private:
    std::function<void(const diesel::KeyEvent&)> key_handler_;
};

} // namespace

int main() {
    int failures = 0;

    FakeWindow window;
    int received_count = 0;
    int received_key = -1;
    bool received_pressed = false;

    window.set_key_handler([&](const diesel::KeyEvent& e) {
        ++received_count;
        received_key = e.key;
        received_pressed = e.pressed;
    });

    window.simulate_key(65, true); // a press of key code 65

    if (received_count != 1) {
        std::fprintf(stderr,
                     "FAIL: handler received %d events, expected 1 — the seam "
                     "did not deliver the key event\n",
                     received_count);
        ++failures;
    }
    if (received_key != 65 || !received_pressed) {
        std::fprintf(stderr,
                     "FAIL: handler saw key=%d pressed=%d, expected key=65 "
                     "pressed=1 — the KeyEvent did not survive the seam\n",
                     received_key, static_cast<int>(received_pressed));
        ++failures;
    }

    // A release is a distinct event (pressed=false) — the seam carries the
    // state, not just "something happened".
    window.simulate_key(65, false);
    if (received_count != 2 || received_pressed) {
        std::fprintf(stderr,
                     "FAIL: the release event was not delivered correctly "
                     "(count=%d pressed=%d)\n",
                     received_count, static_cast<int>(received_pressed));
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5b_input: PASS (the input seam delivers a key event "
                    "— press AND release — to a registered handler; "
                    "backend-agnostic KeyEvent)\n");
    }
    return failures == 0 ? 0 : 1;
}