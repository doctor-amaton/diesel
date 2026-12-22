// D5j-5a — the MOTION SOURCE: wl_pointer motion must reach the tracked pointer
// position so the mouse-relative glass (the Vista shine) can follow the cursor.
// The binding (test_d5j_mouse_uniform) proves the shader READS pointer_position;
// this proves the position is actually UPDATED by motion, and that the update
// marks the tree dirty so the frame loop repaints it (the shader only re-renders
// when something is dirty — graceful idle holds when the mouse is still).
//
// The contract: when the window delivers a motion event at (x,y), the App's
// motion handler sets pointer_position() to (x,y) and marks the root dirty.
//
// RED first: Window has no set_motion_handler, so the App never installs one and
// pointer_position() is never updated by motion.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <functional>
#include <memory>

namespace {

// A window fake that captures the motion handler (the App installs it in run())
// and can deliver a motion event on demand.
class MotionWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}

    void set_motion_handler(
            std::function<void(float, float)> handler) override {
        motion_handler_ = std::move(handler);
    }

    void simulate_motion(float x, float y) {
        if (motion_handler_) {
            motion_handler_(x, y);
        }
    }

private:
    std::function<void(float, float)> motion_handler_;
};

class MotionApp : public diesel::App {
public:
    MotionApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF3366CCu);
        root_->set_width(64.0f);
        root_->set_height(64.0f);
    }
};

}  // namespace

int main() {
    int failures = 0;

    // Reset the tracked position so the test is independent of prior state.
    diesel::pointer_position() = {0.0f, 0.0f};

    MotionWindow window;
    diesel::SkiaBackend backend;
    MotionApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.set_max_frames(2);  // enough to install the handlers, then return
    app.run();

    // Deliver a motion event at (150, 90).
    window.simulate_motion(150.0f, 90.0f);

    // The tracked position must now be (150, 90).
    const auto& pos = diesel::pointer_position();
    if (pos.first != 150.0f || pos.second != 90.0f) {
        std::fprintf(stderr,
                     "FAIL: motion did not update pointer_position — got "
                     "(%f, %f), expected (150, 90)\n",
                     pos.first, pos.second);
        ++failures;
    }

    // The update must mark the tree dirty so the frame loop repaints it (the
    // shader re-renders only on a dirty tree). After run() the tree was clean;
    // the motion handler must have re-dirtied it.
    if (!app.root()->is_dirty()) {
        std::fprintf(stderr,
                     "FAIL: motion did not mark the tree dirty — the shader "
                     "would not re-render to track the cursor\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5j_motion: PASS (motion updates pointer_position to "
                    "(150,90) and marks the tree dirty — the glass can track "
                    "the cursor)\n");
    }
    return failures == 0 ? 0 : 1;
}