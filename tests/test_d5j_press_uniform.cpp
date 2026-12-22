// D5j-2 — the u_press uniform binding: the glass shader must READ the spring.
// The press-spring (D5j-1) stores press_amount on the Component; the glass
// effect (an SkSL string) needs it as a uniform to paint the depressed inner
// shadow. This test pins the binding: an effect declaring `uniform float
// u_press` and emitting it as RED must show red=255 on a PRESSED component
// (press_amount 1) and red=0 on an UNPRESSED one (press_amount 0).
//
// RED first: the LayerPainter seam does not yet carry press_amount, so u_press
// is never bound — both components render with u_press unset (not 1).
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
uint32_t red_of(uint32_t p) { return SkColorGetR(p); }
} // namespace

int main() {
    int failures = 0;

    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFF0000FFu); // blue backdrop (overridden inside the layers)

    // The glass effect's stand-in for this test: emit u_press as RED so the
    // binding is observable in a pixel. (The real glass effect paints a gradient
    // + inner shadow from u_press; this isolates the BINDING.)
    const char* kPressEffect =
        "uniform float u_press; "
        "vec4 main(vec2 inCoords) { "
        "  return vec4(clamp(u_press, 0.0, 1.0), 0.0, 0.0, 1.0); "
        "}";

    // comp_a: PRESSED (press_amount 1) -> u_press 1 -> RED 255.
    auto pressed = std::make_shared<diesel::Component>();
    pressed->set_color(0xFF00FF00u);
    pressed->set_absolute_position(0.0f, 0.0f);
    pressed->set_width(32.0f);
    pressed->set_height(32.0f);
    pressed->set_effect(kPressEffect);
    pressed->press(); // press_amount = 1

    // comp_b: UNPRESSED (press_amount 0) -> u_press 0 -> RED 0 (black).
    auto rest = std::make_shared<diesel::Component>();
    rest->set_color(0xFF00FF00u);
    rest->set_absolute_position(32.0f, 0.0f);
    rest->set_width(32.0f);
    rest->set_height(32.0f);
    rest->set_effect(kPressEffect);
    // no press() — press_amount stays 0

    root->add_child(pressed);
    root->add_child(rest);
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

    // PRESSED: u_press bound to press_amount 1 -> RED 255.
    if (red_of(at(15, 15)) != 255) {
        std::fprintf(stderr,
                     "FAIL: pressed component RED is %d, expected 255 — u_press "
                     "must bind press_amount (1) into the shader\n",
                     red_of(at(15, 15)));
        ++failures;
    }
    // UNPRESSED: u_press bound to press_amount 0 -> RED 0.
    if (red_of(at(47, 15)) != 0) {
        std::fprintf(stderr,
                     "FAIL: unpressed component RED is %d, expected 0 — u_press "
                     "must bind press_amount (0) into the shader\n",
                     red_of(at(47, 15)));
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5j_press_uniform: PASS (u_press binds press_amount: "
                    "pressed -> 255, unpressed -> 0)\n");
    }
    return failures == 0 ? 0 : 1;
}