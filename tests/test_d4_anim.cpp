// D4 shader independence — the enabler: effects animate over time.
// A component's SkSL effect declares `uniform float u_time`; the Compositor
// binds it per frame so the shader runs on its OWN clock — separate from logic
// re-render (which is event-driven/dirty). This test proves an effect's output
// tracks u_time: render the same tree at t=0 and t=1, the pixels differ.
//
// This is the "shaders animate while logic waits" foundation: the shader clock
// advances independently of whether any component is dirty.
//
// RED first: Compositor::render takes no time argument, so the effect has no
// clock to run on and cannot animate.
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

// Render the tree at a given time; return the pixel at (0,0).
uint32_t pixel_at(diesel::Component& root, float time) {
    const auto info = SkImageInfo::MakeN32Premul(64, 64);
    auto surface = SkSurfaces::Raster(info);
    surface->getCanvas()->clear(SK_ColorTRANSPARENT);
    diesel::Compositor compositor;
    diesel::SkiaLayerPainter painter(*surface->getCanvas());
    compositor.render(root, painter, time);
    std::vector<uint32_t> px(static_cast<size_t>(64) * 64);
    surface->readPixels(info, px.data(), 64 * sizeof(uint32_t), 0, 0);
    return px[0];
}
} // namespace

int main() {
    int failures = 0;

    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFF0000FFu); // blue backdrop
    auto comp = std::make_shared<diesel::Component>();
    comp->set_absolute_position(0.0f, 0.0f);
    comp->set_width(64.0f);
    comp->set_height(64.0f);
    // Effect: the R channel tracks u_time (clamped 0..1 -> 0..255). G/B stay 0,
    // so R is an unambiguous readout of the shader clock.
    comp->set_effect(
        "uniform float u_time; "
        "vec4 main(vec2 inCoords) { "
        "  return vec4(clamp(u_time, 0.0, 1.0), 0.0, 0.0, 1.0); "
        "}");
    root->add_child(comp);
    root->layout(64.0f, 64.0f);

    const uint32_t at0 = pixel_at(*root, 0.0f);
    const uint32_t at1 = pixel_at(*root, 1.0f);

    // The effect must animate: R differs between t=0 and t=1.
    if (red_of(at0) == red_of(at1)) {
        std::fprintf(stderr,
                     "FAIL: effect did not animate with time (R identical at "
                     "t=0 and t=1) — no clock wired into the shader\n");
        ++failures;
    }
    // At t=0 R~0; at t=1 R~255 (u_time=1 clamped to 1.0).
    if (red_of(at0) > 10) {
        std::fprintf(stderr, "FAIL: R should be ~0 at t=0, got %u\n",
                     red_of(at0));
        ++failures;
    }
    if (red_of(at1) < 200) {
        std::fprintf(stderr, "FAIL: R should be ~255 at t=1, got %u\n",
                     red_of(at1));
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_anim: PASS (effect animates on its own clock: "
                    "R=%u at t=0 -> R=%u at t=1)\n",
                    red_of(at0), red_of(at1));
    }
    return failures == 0 ? 0 : 1;
}