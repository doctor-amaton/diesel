// D4p-2 — window-space coordinate accumulation: a NESTED layer must paint at
// its WINDOW-space position, not its parent-relative Yoga position. A component
// tree's Yoga x()/y() is PARENT-relative (verified by probe: a grandchild at
// absolute (8,8) inside a parent at (16,16) reports x()=8, not 24). The
// Compositor drew each layer at its raw Yoga x()/y(), so a nested layer landed
// at the wrong window-space spot (the D4p-2 / pre-existing Compositor
// limitation). The fix accumulates the ancestor offset as the walk recurses.
//
// Proof via real pixels: root -> A (red, absolute (16,16), 32x32) -> B (green,
// child of A, absolute (8,8) RELATIVE to A, 16x16). B's window-space home is
// (16,16)+(8,8) = (24,24)-(40,40); its center (32,32) must be GREEN. With the
// bug, B paints at its parent-relative (8,8)-(24,24), so (32,32) is A's RED.
//
// RED first: the Compositor draws B at (8,8), so the pixel at (32,32) is red,
// not green.
#include <diesel/app.hpp>
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include "include/core/SkColor.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

// Captures the presented pixel buffer (test_d4_retained's pattern).
class CapturingWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t* pixels, int w, int h) override {
        pixels_.assign(pixels, pixels + static_cast<size_t>(w) * h * 4);
        return true;
    }
    void dispatch() override {}
    std::vector<uint8_t> pixels_;
};

// A tree: transparent root -> A (red, abs (16,16), 32x32) -> B (green, child of
// A, abs (8,8) relative to A, 16x16). B's window-space position is the ACCUMULATED
// (24,24); its parent-relative Yoga position is (8,8).
class NestedApp : public diesel::App {
public:
    NestedApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0x00000000u); // transparent container
        root_->set_width(64.0f);
        root_->set_height(64.0f);

        auto a = std::make_shared<diesel::Component>();
        a->set_color(0xFFFF0000u); // red
        a->set_absolute_position(16.0f, 16.0f);
        a->set_width(32.0f);
        a->set_height(32.0f);
        root_->add_child(a);

        auto b = std::make_shared<diesel::Component>();
        b->set_color(0xFF00FF00u); // green
        b->set_absolute_position(8.0f, 8.0f); // RELATIVE to A
        b->set_width(16.0f);
        b->set_height(16.0f);
        a->add_child(b);
    }
    bool render_one_frame() { return render_frame(); }
};

} // namespace

int main() {
    int failures = 0;

    CapturingWindow window;
    diesel::SkiaBackend backend;
    NestedApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.mount_view();

    // One frame on a fresh surface = full repaint, so every layer paints.
    app.render_one_frame();

    const auto px_at = [&](int x, int y) {
        return reinterpret_cast<const uint32_t*>(window.pixels_.data())
               [static_cast<size_t>(y) * 64 + x];
    };

    // B's center in WINDOW space: (24,24)+(8,8) = (32,32). Must be green.
    const uint32_t p = px_at(32, 32);
    const uint8_t r = SkColorGetR(p);
    const uint8_t g = SkColorGetG(p);
    const uint8_t b = SkColorGetB(p);
    if (!(r == 0 && g == 255 && b == 0)) {
        std::fprintf(stderr,
                     "FAIL: pixel (32,32) is (%d,%d,%d), expected green "
                     "(0,255,0) — the nested layer B was not drawn at its "
                     "WINDOW-space position (24,24)-(40,40); it painted at its "
                     "parent-relative (8,8) instead\n",
                     r, g, b);
        ++failures;
    }

    // A's own body must still be red (the accumulation did not disturb the
    // parent). (44,44) is inside A (16,16)-(48,48) and outside BOTH B's buggy
    // home (8,8)-(24,24) and B's window-space home (24,24)-(40,40), so it is
    // unambiguously A's red regardless of the fix.
    const uint32_t pa = px_at(44, 44);
    if (!(SkColorGetR(pa) == 255 && SkColorGetG(pa) == 0 &&
          SkColorGetB(pa) == 0)) {
        std::fprintf(stderr,
                     "FAIL: pixel (44,44) is not A's red — the parent layer was "
                     "disturbed by the coordinate accumulation\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_nested_coords: PASS (a nested layer paints at its "
                    "WINDOW-space position — B's center (32,32) is green, the "
                    "accumulated (16,16)+(8,8), not the parent-relative (8,8))\n");
    }
    return failures == 0 ? 0 : 1;
}