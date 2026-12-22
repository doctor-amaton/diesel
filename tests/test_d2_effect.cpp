// D2c — effects are DATA: a layer carries an SkSL source string, the compositor
// compiles it at runtime (SkRuntimeEffect) and binds it as the layer's paint
// shader. This test proves the shader actually runs: a red/blue gradient keyed
// off the pixel coordinates, NOT the layer's flat color.
//
// The SkSL:  vec4 main(vec2 inCoords) { return vec4(x/64, 0, y/64, 1); }
// so G is always 0 and R rises with x, B rises with y. The layer's flat color is
// set to GREEN (G=255); if the shader did NOT run, the pixels would be green.
// Asserting G==0 (and the two gradients) pins that the runtime effect applied.
//
// RED first: diesel::Component::set_effect does not exist yet.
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
uint32_t green_of(uint32_t p) { return SkColorGetG(p); }
uint32_t blue_of(uint32_t p) { return SkColorGetB(p); }
} // namespace

int main() {
    int failures = 0;

    auto root = std::make_shared<diesel::Component>();
    root->set_color(0xFF0000FFu); // blue backdrop

    // A 40x40 layer centered in the canvas. Its flat color is GREEN, but the
    // SkSL effect must override it with a red/blue gradient.
    auto comp = std::make_shared<diesel::Component>();
    comp->set_color(0xFF00FF00u); // green flat fill (must be overridden)
    comp->set_absolute_position(12.0f, 12.0f);
    comp->set_width(40.0f);
    comp->set_height(40.0f);
    comp->set_effect(
        "vec4 main(vec2 inCoords) { "
        "  return vec4(inCoords.x / 64.0, 0.0, inCoords.y / 64.0, 1.0); "
        "}");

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

    // G must be 0 everywhere inside the layer — proof the shader ran (a flat
    // green fill would give G=255).
    if (green_of(at(15, 15)) != 0 || green_of(at(49, 49)) != 0) {
        std::fprintf(stderr, "FAIL: G channel is not 0 (effect did not override "
                             "the flat fill)\n");
        ++failures;
    }
    // R rises with x: (49,15) is further right than (15,15).
    if (!(red_of(at(49, 15)) > red_of(at(15, 15)))) {
        std::fprintf(stderr, "FAIL: R does not rise with x (no x-gradient)\n");
        ++failures;
    }
    // B rises with y: (15,49) is further down than (15,15).
    if (!(blue_of(at(15, 49)) > blue_of(at(15, 15)))) {
        std::fprintf(stderr, "FAIL: B does not rise with y (no y-gradient)\n");
        ++failures;
    }
    // The layer is actually drawn over the blue backdrop (B < 255 inside it).
    if (blue_of(at(15, 15)) >= 255) {
        std::fprintf(stderr, "FAIL: layer not drawn over backdrop\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d2_effect: PASS (runtime SkSL effect overrides flat fill)\n");
    }
    return failures == 0 ? 0 : 1;
}