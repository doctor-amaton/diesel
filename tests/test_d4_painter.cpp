// D4n — the multi-backend seam. The Compositor is a backend-agnostic COMPOSITING
// PASS: it walks the tree, sorts layers into z-order, skips layers outside the
// damage region, and decides each layer's transform. It knows NOTHING about how
// pixels get drawn — that is the LayerPainter's job, and EVERY backend
// implements it. This test uses a RECORDING painter with ZERO Skia, proving the
// compositing logic is reusable by anything that implements LayerPainter (the
// "weird backend" the seam exists for).
//
// Proofs:
//   full render  -> every layer painted, in Z-ORDER (document order deliberately
//                   differs, so a document-order walk would paint them backwards);
//   damage render-> only the layer intersecting the region is painted; the one
//                   outside is skipped; begin_damage/end_damage fire;
//   full render  -> begin_damage/end_damage do NOT fire.
//
// RED first: diesel::LayerPainter does not exist and Compositor::render takes an
// SkCanvas&, not a painter — so this file does not compile.
#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/rect.hpp>
#include <diesel/transform.hpp>

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

// A painter that RECORDS what the Compositor tells it to paint — no pixels, no
// Skia. If this can drive the Compositor, the compositing logic is backend-free.
class RecordingPainter : public diesel::LayerPainter {
public:
    void begin_damage(const diesel::Rect& damage) override {
        began_damage = true;
        damage_rect = damage;
    }
    void end_damage() override { ended_damage = true; }
    void push_layer(const diesel::Rect& bounds,
                    const diesel::Transform&) override {
        pushed.push_back(bounds);
    }
    void paint_layer(const diesel::Rect& bounds, uint32_t argb,
                     const std::string&, float, float) override {
        painted.push_back(Painted{bounds, argb});
    }
    void pop_layer() override {}

    struct Painted {
        diesel::Rect bounds;
        uint32_t argb;
    };

    bool began_damage = false;
    bool ended_damage = false;
    diesel::Rect damage_rect;
    std::vector<diesel::Rect> pushed;
    std::vector<Painted> painted;

    bool has_color(uint32_t argb) const {
        for (const auto& p : painted) {
            if (p.argb == argb) {
                return true;
            }
        }
        return false;
    }
};

const uint32_t kRoot = 0xFF0000FFu; // blue container
const uint32_t kRed = 0xFFFF0000u;  // left half, z = 0
const uint32_t kGreen = 0xFF00FF00u; // right half, z = 1

// root + a red left-half child (z=0) + a green right-half child (z=1). Added in
// the order green-then-red so DOCUMENT order (green, red) is the reverse of Z
// order (red, green) — a document-order walk would paint them backwards.
std::shared_ptr<diesel::Component> make_tree() {
    auto root = std::make_shared<diesel::Component>();
    root->set_color(kRoot);
    root->set_width(64.0f);
    root->set_height(64.0f);

    auto green = std::make_shared<diesel::Component>();
    green->set_color(kGreen);
    green->set_z(1.0f);
    green->set_absolute_position(32.0f, 0.0f);
    green->set_width(32.0f);
    green->set_height(64.0f);

    auto red = std::make_shared<diesel::Component>();
    red->set_color(kRed);
    red->set_z(0.0f);
    red->set_absolute_position(0.0f, 0.0f);
    red->set_width(32.0f);
    red->set_height(64.0f);

    root->add_child(green); // document order: green first ...
    root->add_child(red);   // ... but z-order must paint red (z=0) first.

    root->layout(64.0f, 64.0f);
    return root;
}

} // namespace

int main() {
    int failures = 0;
    auto root = make_tree();

    // ---- Full render: every layer, in z-order (red before green). ----
    {
        RecordingPainter painter;
        diesel::Compositor compositor;
        compositor.render(*root, painter);

        if (painter.painted.size() != 3) {
            std::fprintf(stderr,
                         "FAIL: full render painted %zu layers, expected 3\n",
                         painter.painted.size());
            ++failures;
        }
        if (painter.painted.size() == 3) {
            // z-order: red (z=0) painted BEFORE green (z=1). Document order was
            // green, red — so this proves the Compositor sorts by z.
            if (painter.painted[1].argb != kRed ||
                painter.painted[2].argb != kGreen) {
                std::fprintf(stderr,
                             "FAIL: z-order wrong — expected red then green, "
                             "got %08X then %08X (document order would be the "
                             "reverse)\n",
                             painter.painted[1].argb, painter.painted[2].argb);
                ++failures;
            }
        }
        if (painter.began_damage || painter.ended_damage) {
            std::fprintf(stderr,
                         "FAIL: a full render must not begin/end a damage "
                         "region\n");
            ++failures;
        }
    }

    // ---- Damage render (left half): red intersects, green is skipped. ----
    {
        RecordingPainter painter;
        diesel::Compositor compositor;
        const diesel::Rect damage =
            diesel::Rect::make_xywh(0.0f, 0.0f, 32.0f, 64.0f);
        compositor.render(*root, painter, 0.0f, &damage);

        if (!painter.began_damage || !painter.ended_damage) {
            std::fprintf(stderr,
                         "FAIL: a damage render must begin/end the damage "
                         "region (began=%d ended=%d)\n",
                         static_cast<int>(painter.began_damage),
                         static_cast<int>(painter.ended_damage));
            ++failures;
        }
        if (painter.damage_rect.x() != 0.0f ||
            painter.damage_rect.width() != 32.0f) {
            std::fprintf(stderr, "FAIL: painter got the wrong damage region\n");
            ++failures;
        }
        // The damage-skip proof: red (inside) painted, green (outside, edge-
        // touching only) NOT painted.
        if (!painter.has_color(kRed)) {
            std::fprintf(stderr,
                         "FAIL: the layer inside the damage region (red) was "
                         "not painted\n");
            ++failures;
        }
        if (painter.has_color(kGreen)) {
            std::fprintf(stderr,
                         "FAIL: the layer outside the damage region (green) "
                         "was painted — damage-skip is broken\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_painter: PASS (the Compositor drives a Skia-free "
                    "LayerPainter: z-order paint, damage-skip, begin/end damage "
                    "— the compositing logic is reusable by any backend)\n");
    }
    return failures == 0 ? 0 : 1;
}