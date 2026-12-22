// D4l-3 — the App's retained/damage re-rendering. The App holds a PERSISTENT
// surface (no per-frame reallocation) and passes a DAMAGE region = the union of
// the dirty/animating layers' rects, so only the damaged region is redrawn.
//
// Proof via a spy backend that records the damage region + make_surface calls:
//   frame 1 (ALL layers dirty): damage = the whole tree (0,0,64,64);
//   frame 2 (only A dirty):     damage = A's rect ONLY (0,0,32,64) — LOCALIZED,
//                               not a full repaint;
//   make_surface called exactly ONCE across both frames (the surface is
//   retained, not reallocated);
//   pixels: A's change is painted, B is retained.
//
// RED first: the App passes std::nullopt (a full redraw, no damage region) and
// reallocates the surface every frame — so last_damage is empty, the localized-
// damage assertion fails, and make_surface is called twice.
#include <diesel/app.hpp>
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/rect.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include "include/core/SkColor.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <vector>

namespace {

// Captures the presented pixel buffer.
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

// A spy backend: delegates rendering to a real SkiaBackend (so pixels are
// real) while RECORDING the damage region and the make_surface call count.
class SpyBackend : public diesel::Backend {
public:
    diesel::FeatureLevel feature_level() const override {
        return delegate_.feature_level();
    }
    std::unique_ptr<diesel::Surface> make_surface(int w, int h) override {
        ++make_surface_calls;
        return delegate_.make_surface(w, h);
    }
    void render(const diesel::Component& root, diesel::Surface& surface,
                float time, std::optional<diesel::Rect> damage,
                float pixel_ratio) override {
        last_damage = damage;
        ++render_calls;
        delegate_.render(root, surface, time, damage, pixel_ratio);
    }

    std::optional<diesel::Rect> last_damage;
    int render_calls = 0;
    int make_surface_calls = 0;

private:
    diesel::SkiaBackend delegate_;
};

// A tree: transparent root + A (red, left half) + B (green, right half). The
// test drives render_frame directly (exposed) so it can change A between
// frames and observe the damage region each frame computes.
class DamageApp : public diesel::App {
public:
    DamageApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0x00000000u); // transparent container

        a_ = std::make_shared<diesel::Component>();
        a_->set_color(0xFFFF0000u); // red
        a_->set_absolute_position(0.0f, 0.0f);
        a_->set_width(32.0f);
        a_->set_height(64.0f);

        b_ = std::make_shared<diesel::Component>();
        b_->set_color(0xFF00FF00u); // green
        b_->set_absolute_position(32.0f, 0.0f);
        b_->set_width(32.0f);
        b_->set_height(64.0f);

        root_->add_child(a_);
        root_->add_child(b_);
    }
    // Expose the frame's unit of work so the test drives it directly.
    bool render_one_frame() { return render_frame(); }
    std::shared_ptr<diesel::Component> a() const { return a_; }

private:
    std::shared_ptr<diesel::Component> a_;
    std::shared_ptr<diesel::Component> b_;
};

} // namespace

int main() {
    int failures = 0;

    CapturingWindow window;
    SpyBackend backend;
    DamageApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.mount_view();

    const auto is_red = [](uint32_t p) {
        return SkColorGetR(p) == 255 && SkColorGetG(p) == 0 &&
               SkColorGetB(p) == 0;
    };
    const auto is_green = [](uint32_t p) {
        return SkColorGetR(p) == 0 && SkColorGetG(p) == 255 &&
               SkColorGetB(p) == 0;
    };
    const auto is_blue = [](uint32_t p) {
        return SkColorGetR(p) == 0 && SkColorGetG(p) == 0 &&
               SkColorGetB(p) == 255;
    };
    const auto px_at = [&](int x, int y) {
        return reinterpret_cast<const uint32_t*>(window.pixels_.data())
               [static_cast<size_t>(y) * 64 + x];
    };

    // ---- Frame 1: ALL layers dirty -> damage = the whole tree. ----
    app.render_one_frame();

    if (backend.render_calls != 1) {
        std::fprintf(stderr, "FAIL: frame 1 made %d render calls, expected 1\n",
                     backend.render_calls);
        ++failures;
    }
    if (!backend.last_damage.has_value()) {
        std::fprintf(stderr,
                     "FAIL: frame 1 passed NO damage region — the App is not "
                     "doing damage-tracked re-rendering (it full-redraws)\n");
        ++failures;
    } else {
        const diesel::Rect& d = *backend.last_damage;
        if (d.x() != 0.0f || d.y() != 0.0f || d.width() != 64.0f ||
            d.height() != 64.0f) {
            std::fprintf(stderr,
                         "FAIL: frame 1 damage should be the whole tree "
                         "(0,0,64,64), got (%f,%f,%f,%f)\n",
                         d.x(), d.y(), d.width(), d.height());
            ++failures;
        }
    }
    if (!is_red(px_at(16, 32)) || !is_green(px_at(48, 32))) {
        std::fprintf(stderr, "FAIL: frame 1 pixels wrong (A not red / B not "
                             "green)\n");
        ++failures;
    }

    // ---- Frame 2: only A dirty (turned blue) -> damage = A's rect ONLY. ----
    app.a()->set_color(0xFF0000FFu); // marks A dirty
    app.render_one_frame();

    if (backend.render_calls != 2) {
        std::fprintf(stderr, "FAIL: frame 2 made %d total render calls, "
                             "expected 2\n",
                     backend.render_calls);
        ++failures;
    }
    if (!backend.last_damage.has_value()) {
        std::fprintf(stderr, "FAIL: frame 2 passed NO damage region\n");
        ++failures;
    } else {
        const diesel::Rect& d = *backend.last_damage;
        // LOCALIZED: only A's rect (0,0,32,64), NOT the full tree. This is the
        // proof of dirty-only re-rendering.
        if (d.x() != 0.0f || d.y() != 0.0f || d.width() != 32.0f ||
            d.height() != 64.0f) {
            std::fprintf(stderr,
                         "FAIL: frame 2 damage should be A's rect ONLY "
                         "(0,0,32,64) — dirty-only — got (%f,%f,%f,%f)\n",
                         d.x(), d.y(), d.width(), d.height());
            ++failures;
        }
    }
    if (!is_blue(px_at(16, 32))) {
        std::fprintf(stderr, "FAIL: frame 2 A region is not blue (the dirty "
                             "layer was not repainted)\n");
        ++failures;
    }
    if (!is_green(px_at(48, 32))) {
        std::fprintf(stderr, "FAIL: frame 2 B region is not the retained "
                             "green\n");
        ++failures;
    }

    // ---- The surface is RETAINED: make_surface called exactly once. ----
    if (backend.make_surface_calls != 1) {
        std::fprintf(stderr,
                     "FAIL: make_surface called %d times across 2 frames — "
                     "the surface should be retained (1), not reallocated "
                     "every frame\n",
                     backend.make_surface_calls);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_retained: PASS (App retains the surface + passes "
                    "a localized damage region: whole tree when all dirty, "
                    "only the dirty layer's rect otherwise)\n");
    }
    return failures == 0 ? 0 : 1;
}