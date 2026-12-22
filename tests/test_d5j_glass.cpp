// D5j-3b — the GLASS effect, validated. This is the SkSL the Commander's
// intel-hd.png glass buttons ride on: a glossy blue body (bright top -> deep
// blue bottom), a top shine band, and a DEPRESS state (u_press darkens the
// whole body + bites an inner shadow at the edges). The engine bindings
// (u_press from D5j-2, u_ox/u_oy/u_w/u_h from D5j-3a) feed it.
//
// This test pins the LOOK deterministically (the carb glass_button reuses this
// exact effect): a gradient (top brighter than bottom) and a depressed state
// (pressed darker than at rest). Colors are tuned live against the Commander's
// eye; the MATH is what this test owns.
//
// The effect string here is the CANONICAL glass effect — carb's glass_button
// carries an identical copy (carb cannot be included by diesel, so the two are
// kept in sync by hand; change one, change both).
#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/skia_backend.hpp>

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

// THE glass effect (canonical — mirrors carb's copy).
const char* kGlassEffect =
    "uniform float u_ox; uniform float u_oy; "
    "uniform float u_w;  uniform float u_h;  "
    "uniform float u_press;                          \n"
    "vec4 main(vec2 inCoords) {                      \n"
    "  vec2 local = inCoords - vec2(u_ox, u_oy);     \n"
    "  float ly = local.y / max(u_h, 1.0);           \n"
    // glossy blue body: bright top -> deep blue bottom
    "  vec3 col = mix(vec3(0.55,0.70,0.90),          \n"
    "                 vec3(0.13,0.27,0.52), ly);     \n"
    // top shine: a bright band catching the light across the upper region
    "  col += vec3(smoothstep(0.5, 0.0, ly) * 0.35); \n"
    // depressed: the body darkens, and an inner shadow bites the edges
    "  col *= (1.0 - u_press * 0.20);                \n"
    "  float edge = min(min(local.x, u_w - local.x), \n"
    "                   min(local.y, u_h - local.y));\n"
    "  float inner = (1.0 - smoothstep(0.0, 5.0, edge)) * u_press;\n"
    "  col *= (1.0 - inner * 0.5);                   \n"
    // D5j-5b: ROUNDED CORNERS via a signed-distance field. The rounded-rect
    // SDF yields coverage 1 inside the shape, 0 outside, anti-aliased at the
    // edge; the color is premultiplied by coverage so the corners are truly
    // transparent (the root shows through), not a dark halo.
    "  float radius = 8.0;                           \n"
    "  vec2 halfSize = vec2(u_w, u_h) * 0.5;         \n"
    "  vec2 p = local - halfSize;                    \n"
    "  vec2 q = abs(p) - halfSize + radius;          \n"
    "  float sd = min(max(q.x, q.y), 0.0)            \n"
    "           + length(max(q, 0.0)) - radius;      \n"
    "  float cov = 1.0 - smoothstep(-1.0, 1.0, sd);  \n"
    "  return vec4(clamp(col, 0.0, 1.0) * cov, cov); \n"
    "}";

int luma(uint32_t p) {
    return ((p >> 16) & 0xFF) + ((p >> 8) & 0xFF) + (p & 0xFF);
}

}  // namespace

int main() {
    int failures = 0;

    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFF000000u);

    // A: at rest. B: pressed. Same size so the gradient lines up.
    auto rest = std::make_shared<diesel::Component>();
    rest->set_color(0xFF000000u);
    rest->set_absolute_position(10.0f, 10.0f);
    rest->set_width(60.0f);
    rest->set_height(40.0f);
    rest->set_effect(kGlassEffect);

    auto pressed = std::make_shared<diesel::Component>();
    pressed->set_color(0xFF000000u);
    pressed->set_absolute_position(90.0f, 10.0f);
    pressed->set_width(60.0f);
    pressed->set_height(40.0f);
    pressed->set_effect(kGlassEffect);
    pressed->press(); // u_press = 1

    root->add_child(rest);
    root->add_child(pressed);
    root->layout(170.0f, 60.0f);

    const auto info = SkImageInfo::MakeN32Premul(170, 60);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        std::fprintf(stderr, "FAIL: could not create Skia raster surface\n");
        return 1;
    }
    surface->getCanvas()->clear(SK_ColorTRANSPARENT);

    diesel::Compositor compositor;
    diesel::SkiaLayerPainter painter(*surface->getCanvas());
    compositor.render(*root, painter);

    std::vector<uint32_t> px(static_cast<size_t>(170) * 60);
    surface->readPixels(info, px.data(), 170 * sizeof(uint32_t), 0, 0);
    const auto at = [&](int x, int y) {
        return px[static_cast<size_t>(y) * 170 + x];
    };

    // Gradient: the REST button's top (canvas (40,15)) is brighter than its
    // bottom (canvas (40,45)) — the glossy body runs bright-to-deep.
    const int top = luma(at(40, 15));
    const int bottom = luma(at(40, 45));
    if (top <= bottom) {
        std::fprintf(stderr,
                     "FAIL: no glass gradient — top luma %d should exceed "
                     "bottom luma %d\n",
                     top, bottom);
        ++failures;
    }

    // Depressed: the PRESSED button's center (canvas (120,30)) is darker than
    // the REST button's center (canvas (40,30)) — u_press darkens the body.
    const int rest_c = luma(at(40, 30));
    const int press_c = luma(at(120, 30));
    if (press_c >= rest_c) {
        std::fprintf(stderr,
                     "FAIL: pressed button not darker — pressed luma %d should "
                     "be below rest luma %d (u_press must depress)\n",
                     press_c, rest_c);
        ++failures;
    }

    // The inner shadow bites the EDGES: the pressed button's edge (canvas
    // (92,30), 2px in) is darker than its own center — the inset shadow.
    const int press_edge = luma(at(92, 30));
    if (press_edge >= press_c) {
        std::fprintf(stderr,
                     "FAIL: no inner shadow — pressed edge luma %d should be "
                     "below its center luma %d\n",
                     press_edge, press_c);
        ++failures;
    }

    // D5j-5b: ROUNDED CORNERS. The REST button's extreme corner (canvas
    // (11,11), 1px inside its (10,10) origin) lies OUTSIDE the rounded shape —
    // the black root shows through, so it reads dark. A square glass would
    // paint glass there (bright). This demands the SDF corner rounding.
    const int corner = luma(at(11, 11));
    if (corner > 30) {
        std::fprintf(stderr,
                     "FAIL: corner not rounded — corner luma %d should be dark "
                     "(black root through the rounded corner), expected < 30\n",
                     corner);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5j_glass: PASS (glass gradient %d>%d, depressed "
                    "%d<%d, inner shadow bites the edge, corner %d rounded)\n",
                    top, bottom, press_c, rest_c, corner);
    }
    return failures == 0 ? 0 : 1;
}