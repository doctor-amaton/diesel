// D1b — the engine draws its tree: a laid-out component tree rendered to an
// offscreen raster surface through the Backend seam (SkiaBackend composes the
// Compositor), pixels read back and asserted. D4k: rendered through the Backend
// seam with EXPLICIT per-component colors — the depth-indexed palette
// placeholder is retired, so a component's color is its own now, not a palette
// slot. The assertions are unchanged in spirit: root-only pixel = root color,
// child pixel = child color.
//
// Skia includes are skia-native ("include/core/..."); the include root
// (include/skia) is supplied by the lib's publicIncludeDirs.
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>

#include "include/core/SkColor.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

int main() {
    int failures = 0;

    // Tree: root fills 64x64 (red); one child 32x32 at the top-left (green)
    // drawn on top of it.
    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFFFF0000u); // red — the component's own color now
    auto child = std::make_shared<diesel::Component>();
    child->set_color(0xFF00FF00u); // green
    child->set_width(32.0f);
    child->set_height(32.0f);
    root->add_child(child);
    root->layout(64.0f, 64.0f);

    // Offscreen raster surface through the Backend seam — no window, no GPU:
    // the headless contract.
    diesel::SkiaBackend backend;
    auto surface = backend.make_surface(64, 64);
    if (!surface) {
        std::fprintf(stderr, "FAIL: could not create raster surface\n");
        return 1;
    }
    surface->clear(0); // transparent backdrop

    backend.render(*root, *surface, 0.0f);

    // Read the pixels back.
    std::vector<uint32_t> px(static_cast<size_t>(64) * 64);
    surface->read_pixels(reinterpret_cast<uint8_t*>(px.data()),
                         64 * sizeof(uint32_t));
    const auto at = [&](int x, int y) {
        return px[static_cast<size_t>(y) * 64 + x];
    };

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