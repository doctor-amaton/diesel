// D2a — the compositor composites in Z-ORDER, not document order. Two
// overlapping absolute-positioned layers: the one declared FIRST but given the
// HIGHER z must win the overlap. If the compositor drew in document order the
// second-declared layer would sit on top and this test fails — so asserting the
// higher-z layer on top pins z-order compositing.
//
// RED first: diesel::Compositor (and Component's z/color/absolute API) do not
// exist yet.
#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/skia_backend.hpp> // SkiaLayerPainter — the Skia paint half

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

    // Layer A: declared FIRST, but z=2 (should end up ON TOP).
    auto a = std::make_shared<diesel::Component>();
    a->set_color(0xFFFF0000u); // red
    a->set_z(2.0f);
    a->set_absolute_position(0.0f, 0.0f);
    a->set_width(40.0f);
    a->set_height(40.0f);

    // Layer B: declared SECOND, z=1 (should end up UNDER A).
    auto b = std::make_shared<diesel::Component>();
    b->set_color(0xFF00FF00u); // green
    b->set_z(1.0f);
    b->set_absolute_position(20.0f, 20.0f);
    b->set_width(40.0f);
    b->set_height(40.0f);

    root->add_child(a);
    root->add_child(b);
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

    // Overlap region (20,20)-(40,40): A (z=2) must be on top -> red.
    if (!near_color(at(30, 30), 255, 0, 0)) {
        std::fprintf(stderr, "FAIL: overlap (30,30) is not A/red (z-order wrong)\n");
        ++failures;
    }
    // A-only region: red.
    if (!near_color(at(5, 5), 255, 0, 0)) {
        std::fprintf(stderr, "FAIL: A-only (5,5) is not red\n");
        ++failures;
    }
    // B-only region: green.
    if (!near_color(at(50, 50), 0, 255, 0)) {
        std::fprintf(stderr, "FAIL: B-only (50,50) is not green\n");
        ++failures;
    }
    // Root-only region: blue.
    if (!near_color(at(62, 62), 0, 0, 255)) {
        std::fprintf(stderr, "FAIL: root-only (62,62) is not blue\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d2_compositor: PASS (z-order compositing, not document order)\n");
    }
    return failures == 0 ? 0 : 1;
}