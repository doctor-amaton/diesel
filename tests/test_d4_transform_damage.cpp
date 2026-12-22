// D4p-1 — the damage region must cover a layer's TRANSFORMED extent, not just
// its layout bounds. A rotated layer paints past its layout bounds (the rotated
// tips), so the damage region — the region the compositor repaints — must be the
// bounding box of the TRANSFORMED rect. Otherwise the rotated tips fall outside
// the damage region and get clipped (the D4l known limitation, verbatim:
// "transformed layers need a damage rect covering their TRANSFORMED extent").
//
// Proof via a spy backend that records the damage region (test_d4_retained's
// pattern):
//   a 40x40 layer at (12,12) rotated 45° around its center (32,32). Its layout
//   bounds are (12,12,40,40); its TRANSFORMED extent is the bounding box of the
//   rotated square = the diagonal, 40*sqrt(2) ≈ 56.57, i.e. ≈(3.72,3.72,56.57,
//   56.57). The damage region must be the transformed extent, NOT the 40x40
//   layout bounds. A point at (32,8) — inside the transformed extent but OUTSIDE
//   the layout bounds — must be covered by the damage region.
//
// RED first: compute_damage uses the LAYOUT bounds, so the damage region is
// (12,12,40,40) — width 40 (not ~56.57) and it does NOT contain (32,8).
#include <diesel/app.hpp>
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/rect.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/transform.hpp>
#include <diesel/window.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>

namespace {

// A spy backend: delegates to a real SkiaBackend while RECORDING the damage
// region (same pattern as test_d4_retained).
class SpyBackend : public diesel::Backend {
public:
    diesel::FeatureLevel feature_level() const override {
        return delegate_.feature_level();
    }
    std::unique_ptr<diesel::Surface> make_surface(int w, int h) override {
        return delegate_.make_surface(w, h);
    }
    void render(const diesel::Component& root, diesel::Surface& surface,
                float time, std::optional<diesel::Rect> damage,
                float pixel_ratio) override {
        last_damage = damage;
        delegate_.render(root, surface, time, damage, pixel_ratio);
    }
    std::optional<diesel::Rect> last_damage;

private:
    diesel::SkiaBackend delegate_;
};

class CapturingWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}
};

// A tree: transparent root + a single RED 40x40 layer rotated 45° around its
// center. The rotated layer is the only dirty one, so the (retained-surface)
// damage region = its painted (transformed) extent.
class RotatedDamageApp : public diesel::App {
public:
    RotatedDamageApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0x00000000u); // transparent container
        root_->set_width(64.0f);
        root_->set_height(64.0f);

        a_ = std::make_shared<diesel::Component>();
        a_->set_color(0xFFFF0000u); // red
        a_->set_absolute_position(12.0f, 12.0f);
        a_->set_width(40.0f);
        a_->set_height(40.0f);
        a_->set_transform(diesel::Transform::make_rotate(45.0f));
        root_->add_child(a_);

        // Clean the root AFTER add_child (add_child marks it dirty) so ONLY the
        // rotated layer is dirty.
        root_->clear_dirty();
    }
    bool render_one_frame() { return render_frame(); }
    std::shared_ptr<diesel::Component> a() const { return a_; }

private:
    std::shared_ptr<diesel::Component> a_;
};

} // namespace

int main() {
    int failures = 0;

    CapturingWindow window;
    SpyBackend backend;
    RotatedDamageApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.mount_view();

    // Frame 1 builds the persistent surface — a FRESH surface always full-
    // repaints (D4l-3a), so compute_damage is not exercised here.
    app.render_one_frame();

    // Mark the rotated layer dirty again, then render on the RETAINED surface:
    // frame 2 is where compute_damage runs, and its damage region must be the
    // layer's TRANSFORMED extent.
    app.a()->mark_dirty();
    app.render_one_frame();

    if (!backend.last_damage.has_value()) {
        std::fprintf(stderr, "FAIL: no damage region passed\n");
        ++failures;
    } else {
        const diesel::Rect& d = *backend.last_damage;
        // The transformed extent of a 40x40 square rotated 45° is the diagonal:
        // 40*sqrt(2) ≈ 56.57 — NOT the 40x40 layout bounds.
        const float expected = 40.0f * std::sqrt(2.0f);
        if (std::fabs(d.width() - expected) > 1.0f ||
            std::fabs(d.height() - expected) > 1.0f) {
            std::fprintf(stderr,
                         "FAIL: damage region is (%f,%f,%f,%f) — width/height "
                         "should be the TRANSFORMED extent (~%.2f, the "
                         "diagonal), not the 40x40 layout bounds\n",
                         d.x(), d.y(), d.width(), d.height(), expected);
            ++failures;
        }
        // A point inside the transformed extent but OUTSIDE the layout bounds
        // (12,12,40,40) must be covered: (32,8) sits above the layout bounds'
        // top edge (y=12) but inside the rotated square's bounding box.
        const bool covers_tip = d.x() <= 32.0f && 32.0f <= d.right() &&
                                d.y() <= 8.0f && 8.0f <= d.bottom();
        if (!covers_tip) {
            std::fprintf(stderr,
                         "FAIL: damage region (%f,%f,%f,%f) does not cover the "
                         "rotated layer's tip at (32,8) — the damage rect must "
                         "cover the TRANSFORMED extent, not the layout bounds\n",
                         d.x(), d.y(), d.width(), d.height());
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_transform_damage: PASS (the damage region covers "
                    "the layer's TRANSFORMED extent ~%.2f, not the 40x40 layout "
                    "bounds)\n",
                    40.0f * std::sqrt(2.0f));
    }
    return failures == 0 ? 0 : 1;
}