// D1b — the engine draws its tree: a laid-out component tree rendered to an
// offscreen Skia raster surface, pixels read back and asserted. RED first:
// this fails to compile until diesel::Renderer exists.
//
// Skia includes are skia-native ("include/core/..."); the include root
// (include/skia) is supplied by the lib's publicIncludeDirs.
#include <diesel/component.hpp>
#include <diesel/renderer.hpp>

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

int main() {
    int failures = 0;

    // Tree: root fills 64x64 (depth 0); one child 32x32 at the top-left
    // (depth 1) drawn on top of it.
    auto root = std::make_shared<diesel::Component>();
    auto child = std::make_shared<diesel::Component>();
    child->set_width(32.0f);
    child->set_height(32.0f);
    root->add_child(child);
    root->layout(64.0f, 64.0f);

    // Offscreen raster surface — no window, no GPU: the headless contract.
    const auto info = SkImageInfo::MakeN32Premul(64, 64);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        std::fprintf(stderr, "FAIL: could not create Skia raster surface\n");
        return 1;
    }
    surface->getCanvas()->clear(SK_ColorTRANSPARENT);

    diesel::Renderer renderer;
    renderer.render(*root, *surface->getCanvas());

    // Read the pixels back.
    std::vector<uint32_t> px(static_cast<size_t>(64) * 64);
    surface->readPixels(info, px.data(), 64 * sizeof(uint32_t), 0, 0);
    const auto at = [&](int x, int y) { return px[static_cast<size_t>(y) * 64 + x]; };

    const auto is_red = [](uint32_t p) {
        return SkColorGetR(p) == 255 && SkColorGetG(p) == 0 &&
               SkColorGetB(p) == 0 && SkColorGetA(p) == 255;
    };
    const auto is_green = [](uint32_t p) {
        return SkColorGetR(p) == 0 && SkColorGetG(p) == 255 &&
               SkColorGetB(p) == 0 && SkColorGetA(p) == 255;
    };

    // (48,48) is root-only (child occupies the top-left 32x32) -> red.
    if (!is_red(at(48, 48))) {
        std::fprintf(stderr, "FAIL: (48,48) is not the root color (red)\n");
        ++failures;
    }
    // (16,16) is inside the child, drawn over the root -> green.
    if (!is_green(at(16, 16))) {
        std::fprintf(stderr, "FAIL: (16,16) is not the child color (green)\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d1_skia: PASS (skia rendered the component tree)\n");
    }
    return failures == 0 ? 0 : 1;
}