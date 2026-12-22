// D5j-5b-2 — the CURSOR-RELATIVE SHINE (the Vista glass). The glass tracks the
// cursor: a glow centered on the pointer's LOCAL position, with NEARBY-HOVER (a
// proximity anticipation glow as the cursor approaches, before it arrives) and
// TRUE HOVER (a full highlight once the cursor is over). This is the Windows
// Vista follow-the-mouse treatment the Commander called for.
//
// The test pins that the highlight TRACKS the pointer: set the pointer over one
// spot and the pixel under it brightens; move the pointer and the bright pixel
// MOVES with it. The shine is measured at the SAME height (the same static
// gradient), so any brightness difference is purely the cursor glow — never the
// gradient.
//
// RED first: the canonical effect does not yet read u_mx/u_my (its shine is a
// static top band), so the highlight does not follow the cursor.
#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/skia_backend.hpp>

#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

#include "glass_effect.hpp"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

int luma(uint32_t p) {
    return ((p >> 16) & 0xFF) + ((p >> 8) & 0xFF) + (p & 0xFF);
}

}  // namespace

int main() {
    int failures = 0;

    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFF000000u);

    // One glass layer at (10,10), 60x40.
    auto glass = std::make_shared<diesel::Component>();
    glass->set_color(0xFF000000u);
    glass->set_absolute_position(10.0f, 10.0f);
    glass->set_width(60.0f);
    glass->set_height(40.0f);
    glass->set_effect(kGlassEffect);

    root->add_child(glass);
    root->layout(80.0f, 60.0f);

    const auto info = SkImageInfo::MakeN32Premul(80, 60);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        std::fprintf(stderr, "FAIL: could not create Skia raster surface\n");
        return 1;
    }

    // Render the tree with the pointer at (mx, my); return the pixel buffer.
    // pointer_position() is the static seam the painter binds to u_mx/u_my.
    auto render_with_pointer = [&](float mx, float my) {
        diesel::pointer_position() = {mx, my};
        surface->getCanvas()->clear(SK_ColorTRANSPARENT);
        diesel::Compositor compositor;
        diesel::SkiaLayerPainter painter(*surface->getCanvas());
        compositor.render(*root, painter);
        std::vector<uint32_t> px(static_cast<size_t>(80) * 60);
        surface->readPixels(info, px.data(), 80 * sizeof(uint32_t), 0, 0);
        return px;
    };
    const auto at = [](const std::vector<uint32_t>& px, int x, int y) {
        return luma(px[static_cast<size_t>(y) * 80 + x]);
    };

    // 1. TRUE HOVER: the pointer over the lower-LEFT (canvas (25,45) = local
    //    (15,35)). The pixel under it (25,45) must be brighter than a
    //    same-height pixel far from it (55,45).
    auto px_left = render_with_pointer(25.0f, 45.0f);
    const int under_left = at(px_left, 25, 45);
    const int far_left = at(px_left, 55, 45);
    if (under_left <= far_left + 20) {
        std::fprintf(stderr,
                     "FAIL: no cursor glow under the pointer — under %d vs far "
                     "%d (expected under > far + 20)\n",
                     under_left, far_left);
        ++failures;
    }

    // 2. The highlight MOVES: the pointer to the lower-RIGHT (canvas (55,45)).
    //    Now (55,45) is under the pointer (bright) and (25,45) is far (dark) —
    //    the shine followed the cursor.
    auto px_right = render_with_pointer(55.0f, 45.0f);
    const int under_right = at(px_right, 55, 45);
    const int far_right = at(px_right, 25, 45);
    if (under_right <= far_right + 20) {
        std::fprintf(stderr,
                     "FAIL: the highlight did not move with the pointer — "
                     "under %d vs far %d (expected under > far + 20)\n",
                     under_right, far_right);
        ++failures;
    }

    // 3. NEARBY-HOVER: the pointer just OUTSIDE the left edge (canvas (2,30),
    //    8px away). The near edge (canvas (11,30)) must still glow — the
    //    anticipation before the cursor arrives — brighter than a far pixel.
    auto px_near = render_with_pointer(2.0f, 30.0f);
    const int near_edge = at(px_near, 11, 30);
    const int far_edge = at(px_near, 60, 30);
    if (near_edge <= far_edge + 20) {
        std::fprintf(stderr,
                     "FAIL: no nearby-hover glow — near edge %d vs far %d "
                     "(expected near > far + 20)\n",
                     near_edge, far_edge);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5j_glass_shine: PASS (the shine tracks the cursor: "
                    "left %d>%d, right %d>%d, nearby %d>%d)\n",
                    under_left, far_left, under_right, far_right,
                    near_edge, far_edge);
    }
    return failures == 0 ? 0 : 1;
}