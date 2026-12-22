// D5j-3a — layer-geometry uniforms: the glass button's gradient/highlight/
// inner-shadow must be LOCAL to the layer. The probe (D5j-3) proved an
// SkRuntimeEffect's inCoords is CANVAS-space, so a shader that paints a
// top-to-bottom glass gradient needs the layer's origin + size to localize:
// local = inCoords - origin, normalized by size. This test pins the binding:
// an effect emitting u_w/u_h/u_ox as flat R/G/B must show the layer's real
// geometry (a 30x20 layer at (20,10) -> R=30, G=20, B=20).
//
// RED first: the painter does not yet bind u_ox/u_oy/u_w/u_h — they read 0.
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
} // namespace

int main() {
    int failures = 0;

    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFF0000FFu);

    // A 30x20 layer at (20,10). The effect emits its geometry as flat color.
    auto layer = std::make_shared<diesel::Component>();
    layer->set_color(0xFF000000u);
    layer->set_absolute_position(20.0f, 10.0f);
    layer->set_width(30.0f);
    layer->set_height(20.0f);
    layer->set_effect(
        "uniform float u_ox; uniform float u_oy; "
        "uniform float u_w;  uniform float u_h;  "
        "vec4 main(vec2 inCoords) { "
        "  return vec4(u_w / 255.0, u_h / 255.0, u_ox / 255.0, 1.0); "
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
    // Sample the layer's interior (canvas (30,15) is inside the 20..50 x 10..30
    // layer). The flat color is uniform, so any interior pixel works.
    const uint32_t p = px[static_cast<size_t>(15) * 64 + 30];
    const int r = chan(p, 16), g = chan(p, 8), b = chan(p, 0);

    if (std::abs(r - 30) > 2 || std::abs(g - 20) > 2 || std::abs(b - 20) > 2) {
        std::fprintf(stderr,
                     "FAIL: geometry uniforms not bound — got R=%d G=%d B=%d, "
                     "expected ~30/20/20 (u_w/u_h/u_ox of a 30x20@(20,10) "
                     "layer)\n",
                     r, g, b);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5j_layer_geom: PASS (u_ox/u_oy/u_w/u_h bind the "
                    "layer geometry: 30x20@(20,10) reads 30/20/20)\n");
    }
    return failures == 0 ? 0 : 1;
}