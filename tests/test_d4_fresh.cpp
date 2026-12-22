// D4l-3a — a freshly-created surface (first frame OR resize) has NO retained
// pixels, so it must get a FULL repaint — even for components that are CLEAN.
// Only a surface that already holds pixels uses the localized damage region.
// Without this, a resize would blank the window: the tree is clean after the
// last frame's clear_dirty_tree, so compute_damage yields an EMPTY region and
// the brand-new surface renders nothing.
//
// Proof: an opaque backdrop (root, red) + a child (blue). The root is marked
// CLEAN (clear_dirty) but the child is dirty. On the FIRST frame (new surface),
// the backdrop must still be painted. If the App used the localized damage
// region here, the clean backdrop would be skipped -> its region transparent.
//
// RED first: the App uses compute_damage on every frame (including the first),
// so the clean backdrop is skipped on the fresh surface -> backdrop transparent.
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

// Opaque red backdrop (64x64) + a blue child (32x32 at 16,16). The backdrop is
// marked CLEAN; the child stays dirty.
class FreshApp : public diesel::App {
public:
    FreshApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFFFF0000u); // opaque red backdrop
        root_->set_width(64.0f);
        root_->set_height(64.0f);

        auto child = std::make_shared<diesel::Component>();
        child->set_color(0xFF0000FFu); // blue
        child->set_absolute_position(16.0f, 16.0f);
        child->set_width(32.0f);
        child->set_height(32.0f);
        root_->add_child(child);

        root_->clear_dirty(); // backdrop CLEAN; the child stays dirty
    }
    bool render_one_frame() { return render_frame(); }
};

} // namespace

int main() {
    int failures = 0;

    CapturingWindow window;
    diesel::SkiaBackend backend;
    FreshApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.mount_view();
    app.render_one_frame(); // first frame on a FRESH surface

    if (window.pixels_.empty()) {
        std::fprintf(stderr, "FAIL: nothing presented\n");
        return 1;
    }
    const auto* row = reinterpret_cast<const uint32_t*>(window.pixels_.data());
    const auto at = [&](int x, int y) {
        return row[static_cast<size_t>(y) * 64 + x];
    };
    const auto is_red = [](uint32_t p) {
        return SkColorGetR(p) == 255 && SkColorGetG(p) == 0 &&
               SkColorGetB(p) == 0;
    };
    const auto is_blue = [](uint32_t p) {
        return SkColorGetR(p) == 0 && SkColorGetG(p) == 0 &&
               SkColorGetB(p) == 255;
    };

    // (8,8) is backdrop-only (outside the child at 16,16-48,48) -> red. The
    // backdrop is CLEAN, but the surface is FRESH -> it must be painted.
    if (!is_red(at(8, 8))) {
        std::fprintf(stderr,
                     "FAIL: backdrop (8,8) is not red — a fresh surface skipped "
                     "the clean backdrop; it needs a FULL repaint (a resize "
                     "would blank the window)\n");
        ++failures;
    }
    // (32,32) is inside the child -> blue (dirty, painted).
    if (!is_blue(at(32, 32))) {
        std::fprintf(stderr, "FAIL: child (32,32) is not blue\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_fresh: PASS (a fresh surface fully repaints — even "
                    "clean layers — so a first frame / resize is never blank)\n");
    }
    return failures == 0 ? 0 : 1;
}