// D5b-2 — the input seam: POINTER events (button press/release) reach a
// registered handler, with position (for hit-testing) + button + state. RED:
// diesel::PointerEvent does not exist and Window has no set_pointer_handler.
//
// The companion to D5b-1 (keyboard). A button click is a press + release on a
// component; the position is what lets the App hit-test WHICH component the
// pointer is over (D5b-4). The real Wayland binding (wl_pointer) is D5b-3.
#include <diesel/input.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <functional>

namespace {

class FakeWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}

    void set_pointer_handler(
            std::function<void(const diesel::PointerEvent&)> handler) override {
        pointer_handler_ = std::move(handler);
    }

    void simulate_pointer(float x, float y, int button, bool pressed) {
        if (pointer_handler_) {
            pointer_handler_(diesel::PointerEvent{x, y, button, pressed});
        }
    }

private:
    std::function<void(const diesel::PointerEvent&)> pointer_handler_;
};

} // namespace

int main() {
    int failures = 0;

    FakeWindow window;
    int received = 0;
    float rx = 0.0f, ry = 0.0f;
    int rbutton = -99;
    bool rpressed = false;

    window.set_pointer_handler([&](const diesel::PointerEvent& e) {
        ++received;
        rx = e.x;
        ry = e.y;
        rbutton = e.button;
        rpressed = e.pressed;
    });

    // A left-button PRESS at (10,20).
    window.simulate_pointer(10.0f, 20.0f, 0, true);
    if (received != 1 || rx != 10.0f || ry != 20.0f || rbutton != 0 ||
        !rpressed) {
        std::fprintf(stderr,
                     "FAIL: press not delivered (count=%d pos=%f,%f button=%d "
                     "pressed=%d)\n",
                     received, rx, ry, rbutton, static_cast<int>(rpressed));
        ++failures;
    }

    // The RELEASE at the same spot — the click's other half.
    window.simulate_pointer(10.0f, 20.0f, 0, false);
    if (received != 2 || rpressed) {
        std::fprintf(stderr,
                     "FAIL: release not delivered (count=%d pressed=%d)\n",
                     received, static_cast<int>(rpressed));
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5b_pointer: PASS (pointer button press + release "
                    "reach the handler with position, button, and state — the "
                    "click's two halves)\n");
    }
    return failures == 0 ? 0 : 1;
}