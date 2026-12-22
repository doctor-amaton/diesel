// D2b — the compositor TRANSFORMS layers, it does not just draw them in place.
// A 40x40 red layer centered in a 64x64 canvas, rotated 45 degrees around its
// center, becomes a diamond: pixels that were backdrop (outside the
// untransformed rect) become the layer's color, and pixels that were inside the
// untransformed rect fall outside the rotated diamond. Both directions prove
// the compositor applied the matrix, not just painted at the layout position.
//
// D4k-3: the transform is set via diesel's OWN Transform type — no SkMatrix in
// the public API. The compositor converts to the backend's matrix at draw time.
#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/skia_backend.hpp> // SkiaLayerPainter — the Skia paint half
#include <diesel/transform.hpp>

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
bool near_color(uint32_t p, uint32_t r, uint32_t g, uint32_t b) {
    return SkColorGetR(p) == r && SkColorGetG(p) == g && SkColorGetB(p) == b &&
           SkColorGetA(p) == 255;
}
} // namespace

int main() {
    int failures = 0;

    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFF0000FFu); // blue backdrop

    // A 40x40 red layer centered in the 64x64 canvas: (64-40)/2 = 12.
    auto comp = std::make_shared<diesel::Component>();
    comp->set_color(0xFFFF0000u); // red
    comp->set_absolute_position(12.0f, 12.0f);
    comp->set_width(40.0f);
    comp->set_height(40.0f);

    // 45-degree rotation around the layer's center (32,32), via diesel's own
    // Transform — [c -s; s c], the same matrix SkMatrix::MakeAll used to carry.
    comp->set_transform(diesel::Transform::make_rotate(45.0f));

    root->add_child(comp);
    root->layout(64.0f, 64.0f);

    const auto info = SkImageInfo::MakeN32Premul(64, 64);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        std::fprintf(stderr, "FAIL: could not create Skia raster surface\n");
        return 1;
    }
    surface->getCanvas()->clear(SK_ColorTRANSPARENT);

    diesel::Compositor compositor;
    diesel::SkiaLayerPainter painter(*surface->getCanvas());
    compositor.render(*root, painter);

    std::vector<uint32_t> px(static_cast<size_t>(64) * 64);
    surface->readPixels(info, px.data(), 64 * sizeof(uint32_t), 0, 0);
    const auto at = [&](int x, int y) {
        return px[static_cast<size_t>(y) * 64 + x];
    };

    // Center (32,32) is the rotation pivot — always inside the layer -> red.
    if (!near_color(at(32, 32), 255, 0, 0)) {
        std::fprintf(stderr, "FAIL: center (32,32) is not red\n");
        ++failures;
    }
    // (32,5) is inside the rotated diamond (top reach, L1 dist 27 <= 28.28)
    // but OUTSIDE the untransformed rect (y=5 < 12) -> was blue, now red.
    if (!near_color(at(32, 5), 255, 0, 0)) {
        std::fprintf(stderr, "FAIL: (32,5) is not red (rotation did not reach up)\n");
        ++failures;
    }
    // (13,13) is inside the untransformed rect but OUTSIDE the rotated diamond
    // (L1 dist 38 > 28.28) -> was red, now blue.
    if (!near_color(at(13, 13), 0, 0, 255)) {
        std::fprintf(stderr, "FAIL: (13,13) is not blue (rotation did not move pixels)\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d2_transform: PASS (compositor applies layer transforms)\n");
    }
    return failures == 0 ? 0 : 1;
}