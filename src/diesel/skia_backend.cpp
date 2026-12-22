// D4k — the Skia backend: diesel's current highest-tier Backend implementation.
// D4n — it composes the shared (Skia-free) Compositor and supplies the PAINT via
// SkiaLayerPainter: the backend decides HOW pixels get drawn (SkCanvas, SkPaint,
// SkMatrix, SkRuntimeEffect, kSrc clear); the Compositor decides WHICH layers,
// in what order. A deko3d backend would do the same with its own painter and
// reuse the Compositor's walk — that is the multi-backend contract.
#include <diesel/skia_backend.hpp>

#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/rect.hpp>

#include "include/core/SkBlendMode.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkString.h"
#include "include/core/SkSurface.h"
#include "include/effects/SkRuntimeEffect.h"

#include <cstdio>
#include <utility>

namespace diesel {
namespace {

// The shared, stateless compositing pass (the agnostic walk). One instance
// serves all renders; the paint state lives in the tree + the painter.
Compositor compositor;

} // namespace

SkiaSurface::SkiaSurface(sk_sp<SkSurface> surface)
    : surface_(std::move(surface)) {}

int SkiaSurface::width() const { return surface_->width(); }

int SkiaSurface::height() const { return surface_->height(); }

void SkiaSurface::clear(uint32_t argb) {
    surface_->getCanvas()->clear(argb);
}

void SkiaSurface::read_pixels(uint8_t* dst, int row_bytes) {
    const auto info =
        SkImageInfo::MakeN32Premul(surface_->width(), surface_->height());
    surface_->readPixels(info, dst, row_bytes, 0, 0);
}

SkCanvas* SkiaSurface::canvas() const { return surface_->getCanvas(); }

// ---------------------------------------------------------------------------
// SkiaLayerPainter — the Skia paint half of the compositing seam.
// ---------------------------------------------------------------------------

void SkiaLayerPainter::begin_damage(const Rect& damage) {
    const SkRect sk_damage = SkRect::MakeXYWH(damage.x(), damage.y(),
                                              damage.width(), damage.height());
    canvas_.save();
    // D4l: clear the damaged region to transparent. kSrc REPLACES the pixels
    // (an unambiguous clear that does not rely on clear()'s clip behavior).
    SkPaint clear_paint;
    clear_paint.setBlendMode(SkBlendMode::kSrc);
    clear_paint.setColor(SK_ColorTRANSPARENT);
    canvas_.drawRect(sk_damage, clear_paint);
    // Clip subsequent drawing to the damaged region.
    canvas_.clipRect(sk_damage);
}

void SkiaLayerPainter::end_damage() {
    canvas_.restore();
}

void SkiaLayerPainter::push_layer(const Rect& bounds, const Transform& xform) {
    canvas_.save();
    // D2b: apply the layer's transform around its CENTER. The pattern
    // translate(c) -> concat(M) -> translate(-c) maps the pivot (c) to itself
    // and transforms everything else around it. Children drawn inside this
    // save/restore inherit the transform, matching CSS model transforms.
    //
    // D4k-3: the component carries diesel's OWN Transform; convert to Skia's
    // matrix HERE, at draw time — the backend-agnostic type stays out of the
    // paint path's internals, so one tree serves every backend.
    if (!xform.is_identity()) {
        const float cx = bounds.x() + bounds.width() / 2.0f;
        const float cy = bounds.y() + bounds.height() / 2.0f;
        canvas_.translate(cx, cy);
        canvas_.concat(SkMatrix::MakeAll(xform.a(), xform.c(), 0.0f,
                                         xform.b(), xform.d(), 0.0f,
                                         xform.e(), xform.f(), 1.0f));
        canvas_.translate(-cx, -cy);
    }
}

void SkiaLayerPainter::paint_layer(const Rect& bounds, uint32_t argb,
                                   const std::string& effect, float time) {
    const SkRect rect =
        SkRect::MakeXYWH(bounds.x(), bounds.y(), bounds.width(), bounds.height());
    SkPaint paint;
    paint.setColor(SkColorSetARGB((argb >> 24) & 0xFF, (argb >> 16) & 0xFF,
                                  (argb >> 8) & 0xFF, argb & 0xFF));

    // D2c: if the layer carries an SkSL effect, compile it at runtime and bind
    // it as the paint shader — effects are data, not baked C++. (Compiled
    // per-draw for D2c; caching lands when a frame loop demands it.)
    //
    // D4: the shader clock. If the effect declares `uniform float u_time`, bind
    // the frame's time into it via SkRuntimeEffectBuilder — the effect then
    // animates on its OWN clock, independent of the dirty/event-driven logic
    // re-render. findUniform guards the bind: assigning to a missing uniform
    // trips SkDEBUGFAIL (an abort in debug builds), so static effects (no
    // u_time) skip the bind entirely and render exactly as before.
    if (!effect.empty()) {
        const auto result =
            SkRuntimeEffect::MakeForShader(SkString(effect.c_str()));
        if (result.effect) {
            SkRuntimeEffectBuilder builder(result.effect);
            if (result.effect->findUniform("u_time")) {
                builder.uniform("u_time") = time;
            }
            paint.setShader(builder.makeShader());
        } else {
            std::fprintf(stderr, "SkSL compile error: %s\n",
                         result.errorText.c_str());
        }
    }

    canvas_.drawRect(rect, paint);
}

void SkiaLayerPainter::pop_layer() {
    canvas_.restore();
}

// ---------------------------------------------------------------------------
// SkiaBackend
// ---------------------------------------------------------------------------

std::unique_ptr<Surface> SkiaBackend::make_surface(int width, int height) {
    const auto info = SkImageInfo::MakeN32Premul(width, height);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        return nullptr; // allocation failed — honest null, not a crash
    }
    return std::make_unique<SkiaSurface>(std::move(surface));
}

void SkiaBackend::render(const Component& root, Surface& surface, float time,
                         std::optional<Rect> damage) {
    // The seam is typed Surface&; the paint path needs the Skia canvas. Check
    // the concrete type honestly (dynamic_cast) rather than blind-casting —
    // a foreign Surface here is a contract violation, and we say so.
    auto* skia = dynamic_cast<SkiaSurface*>(&surface);
    if (!skia || !skia->canvas()) {
        std::fprintf(stderr,
                     "SkiaBackend::render: surface is not a SkiaSurface\n");
        return;
    }
    // D4n: drive the shared (Skia-free) Compositor through the Skia painter. The
    // damage region stays a diesel::Rect across the seam; the painter converts
    // it to an SkRect (begin_damage), so the conversion happens at the boundary.
    SkiaLayerPainter painter(*skia->canvas());
    if (damage) {
        compositor.render(root, painter, time, &*damage);
    } else {
        compositor.render(root, painter, time);
    }
}

} // namespace diesel