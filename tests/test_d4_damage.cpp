// D4l-2 — the damage-aware render seam. A render carrying a damage REGION
// redraws ONLY the layers intersecting that region; layers outside it are
// SKIPPED and the surface RETAINS their previous pixels. This is the retained/
// damage model's core: skip clean (non-damaged) layers, redraw only the damage.
//
// Proof (through the SkiaBackend seam):
//   1. full-render A (red, left half) + B (green, right half);
//   2. turn B BLUE, but re-render with damage = A's rect ONLY (B excluded).
//      The seam honors damage -> B is outside the region -> SKIPPED -> the
//      right half STAYS green. A seam that ignored damage and repainted
//      everything would turn the right half blue.
//   3. a FULL render (no damage) repaints everything -> the right half turns
//      blue. The contrast pins that the damage path is meaningfully different.
//
// RED first: Backend::render takes no damage region, so the 4-arg call fails
// to compile and the skip is not implemented.
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/rect.hpp>
#include <diesel/skia_backend.hpp>

#include "include/core/SkColor.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

int main() {
    int failures = 0;

    diesel::SkiaBackend backend;
    auto surface = backend.make_surface(64, 64);
    if (!surface) {
        std::fprintf(stderr, "FAIL: make_surface returned null\n");
        return 1;
    }

    // Root: a transparent container (paints nothing visible).
    auto root = std::make_shared<diesel::Component>();
    root->set_color(0x00000000u); // transparent — pure container

    // A: red, left half (0,0)-(32,64).
    auto a = std::make_shared<diesel::Component>();
    a->set_color(0xFFFF0000u);
    a->set_absolute_position(0.0f, 0.0f);
    a->set_width(32.0f);
    a->set_height(64.0f);

    // B: green, right half (32,0)-(64,64).
    auto b = std::make_shared<diesel::Component>();
    b->set_color(0xFF00FF00u);
    b->set_absolute_position(32.0f, 0.0f);
    b->set_width(32.0f);
    b->set_height(64.0f);

    root->add_child(a);
    root->add_child(b);
    root->layout(64.0f, 64.0f);

    const auto read_px = [&]() {
        std::vector<uint32_t> px(64 * 64);
        surface->read_pixels(reinterpret_cast<uint8_t*>(px.data()), 64 * 4);
        return px;
    };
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

    // 1. Full render: left red, right green.
    backend.render(*root, *surface, 0.0f);

    // 2. B -> blue, but re-render with damage = A's rect ONLY (B excluded).
    b->set_color(0xFF0000FFu);
    const diesel::Rect damage =
        diesel::Rect::make_xywh(0.0f, 0.0f, 32.0f, 64.0f);
    backend.render(*root, *surface, 0.0f, damage);

    {
        const auto px = read_px();
        const auto at = [&](int x, int y) {
            return px[static_cast<size_t>(y) * 64 + x];
        };
        // Left half (A's region, inside damage): A redrawn -> red.
        if (!is_red(at(16, 32))) {
            std::fprintf(stderr,
                         "FAIL: damage region (16,32) is not A/red — the "
                         "damaged region was not redrawn\n");
            ++failures;
        }
        // Right half (B's region, OUTSIDE damage): B must be SKIPPED -> stays
        // green from the full render. If the seam repainted everything, this
        // would be blue.
        if (!is_green(at(48, 32))) {
            std::fprintf(stderr,
                         "FAIL: (48,32) is not the retained green — the seam "
                         "repainted B (outside the damage region) instead of "
                         "skipping it; damage tracking is not honored\n");
            ++failures;
        }
    }

    // 3. A FULL render (no damage) repaints everything -> B's blue shows.
    backend.render(*root, *surface, 0.0f);
    {
        const auto px = read_px();
        const uint32_t right = px[static_cast<size_t>(32) * 64 + 48];
        if (!is_blue(right)) {
            std::fprintf(stderr,
                         "FAIL: full render did not repaint B to blue — the "
                         "full path and the damage path behave identically "
                         "(damage is not a real distinction)\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_damage: PASS (damage-region render redraws only "
                    "intersecting layers; layers outside are skipped and the "
                    "surface retains them; a full render repaints all)\n");
    }
    return failures == 0 ? 0 : 1;
}