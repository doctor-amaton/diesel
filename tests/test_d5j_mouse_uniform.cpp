// D5j-5a — the pointer-position uniform binding: the mouse-relative glass
// (the Vista shine/glow that tracks the cursor relative to each layer) needs
// the shader to know WHERE the cursor is. The engine tracks the position in
// pointer_position() (window space); the painter must bind it to any effect
// declaring u_mx/u_my — findUniform-guarded, exactly like u_time/u_press/u_ox.
//
// This test pins the binding by contrast: an effect emitting u_mx/u_my as flat
// R/G must show the tracked pointer position. Set the position to (120, 80);
// the pixel must read ~120/80.
//
// RED first: the painter does not yet bind u_mx/u_my — they read 0.
#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/skia_backend.hpp>

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
uint32_t chan(uint32_t p, int shift) { return (p >> shift) & 0xFF; }
}  // namespace

int main() {
    int failures = 0;

    // The tracked pointer position (window space) — what the shader must read.
    diesel::pointer_position() = {120.0f, 80.0f};

    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFF0000FFu);

    auto layer = std::make_shared<diesel::Component>();
    layer->set_color(0xFF000000u);
    layer->set_absolute_position(0.0f, 0.0f);
    layer->set_width(64.0f);
    layer->set_height(64.0f);
    layer->set_effect(
        "uniform float u_mx; uniform float u_my; "
        "vec4 main(vec2 inCoords) { "
        "  return vec4(u_mx / 255.0, u_my / 255.0, 0.0, 1.0); "
        "}");
    root->add_child(layer);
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
    const uint32_t p = px[static_cast<size_t>(30) * 64 + 30];
    const int r = chan(p, 16), g = chan(p, 8);

    if (std::abs(r - 120) > 2 || std::abs(g - 80) > 2) {
        std::fprintf(stderr,
                     "FAIL: pointer-position uniforms not bound — got R=%d "
                     "G=%d, expected ~120/80 (pointer_position is 120,80)\n",
                     r, g);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5j_mouse_uniform: PASS (u_mx/u_my bind the tracked "
                    "pointer position: (120,80) reads 120/80)\n");
    }
    return failures == 0 ? 0 : 1;
}