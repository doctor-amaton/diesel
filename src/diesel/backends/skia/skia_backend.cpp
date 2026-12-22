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
#include "include/core/SkFont.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkFontTypes.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkString.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTextBlob.h"
#include "include/effects/SkRuntimeEffect.h"
#include "include/ports/SkFontMgr_directory.h"

#include <cstdio>
#include <utility>

namespace diesel {
namespace {

// The shared, stateless compositing pass (the agnostic walk). One instance
// serves all renders; the paint state lives in the tree + the painter.
Compositor compositor;

// D5a: the text typeface, built ONCE and cached. Skia m148 REMOVED
// SkFontMgr::RefDefault(), and a default-constructed SkFont's typeface resolves
// to an EMPTY fallback (no glyphs — the blob comes back with zero bounds), so
// diesel must build a real one: PROBE standard font directories at runtime (never
// a single hardcoded path), create a directory-scanning font manager, and match
// its first family. The font manager is cached ALONGSIDE the typeface so the
// typeface's backing data stays alive. Null = no font found (text silently
// absent — an honest degradation, not a crash).
sk_sp<SkTypeface> text_typeface() {
    static sk_sp<SkFontMgr> manager; // kept alive with the typeface
    static sk_sp<SkTypeface> cached = []() -> sk_sp<SkTypeface> {
        const char* dirs[] = {
            "/usr/share/fonts",
            "/usr/local/share/fonts",
        };
        for (const char* dir : dirs) {
            sk_sp<SkFontMgr> fmg = SkFontMgr_New_Custom_Directory(dir);
            if (!fmg || fmg->countFamilies() <= 0) {
                continue;
            }
            SkString family;
            fmg->getFamilyName(0, &family);
            sk_sp<SkTypeface> tf =
                fmg->matchFamilyStyle(family.c_str(), SkFontStyle::Normal());
            if (tf) {
                manager = std::move(fmg); // the typeface outlives this scope
                return tf;
            }
        }
        return nullptr;
    }();
    return cached;
}

// D5h-3: install the text measurer at LOAD time. Component's Yoga measure
// function calls text_measurer() to get a text run's glyph advance (auto-sizing);
// with this installed the measured width is the SAME SkFont path paint_text draws
// with, so measured width == painted width. The static initializer runs before
// main(); the measurer is only READ during layout (runtime), so the load-order is
// safe. A no-typeface box still measures (SkFont falls back to its default
// metrics) — honest numbers, never a crash.
struct TextMeasurerInstall {
    TextMeasurerInstall() {
        text_measurer() =
            [](const std::string& text, float font_size) -> TextMetrics {
                SkFont font;
                if (sk_sp<SkTypeface> tf = text_typeface()) {
                    font.setTypeface(tf);
                }
                font.setSize(font_size);
                const SkScalar width = font.measureText(
                    text.c_str(), text.size(), SkTextEncoding::kUTF8);
                SkFontMetrics metrics;
                font.getMetrics(&metrics);
                const float height = metrics.fDescent - metrics.fAscent;
                return {width, height};
            };
    }
};
TextMeasurerInstall k_text_measurer_install;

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
                                   const std::string& effect, float time,
                                   float press) {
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
            // D5j-2: the press-spring. If the effect declares `uniform float
            // u_press`, bind the component's depression amount into it — the
            // glass button's inner shadow reads u_press to paint the depressed
            // state. Same findUniform guard: an effect with no u_press skips it.
            if (result.effect->findUniform("u_press")) {
                builder.uniform("u_press") = press;
            }
            // D5j-3a: layer geometry. The probe proved an SkRuntimeEffect's
            // inCoords is CANVAS-space, so a layer-local effect (the glass
            // gradient / top highlight / inner shadow) must localize:
            // local = inCoords - origin, normalized by size. Bound from the
            // bounds the painter already holds — measured at paint time, never
            // hardcoded. Same findUniform guard as u_time/u_press.
            if (result.effect->findUniform("u_ox")) {
                builder.uniform("u_ox") = bounds.x();
            }
            if (result.effect->findUniform("u_oy")) {
                builder.uniform("u_oy") = bounds.y();
            }
            if (result.effect->findUniform("u_w")) {
                builder.uniform("u_w") = bounds.width();
            }
            if (result.effect->findUniform("u_h")) {
                builder.uniform("u_h") = bounds.height();
            }
            // D5j-5a: the pointer position (window space), for the mouse-relative
            // glass — the Vista shine/glow tracks the cursor relative to the
            // layer (local = u_mx/u_my - u_ox/u_oy). Bound from the tracked
            // position; same findUniform guard as the rest.
            if (result.effect->findUniform("u_mx")) {
                builder.uniform("u_mx") = diesel::pointer_position().first;
            }
            if (result.effect->findUniform("u_my")) {
                builder.uniform("u_my") = diesel::pointer_position().second;
            }
            paint.setShader(builder.makeShader());
        } else {
            std::fprintf(stderr, "SkSL compile error: %s\n",
                         result.errorText.c_str());
        }
    }

    canvas_.drawRect(rect, paint);
}

// D5a: draw the layer's text label — SkFont + SkTextBlob, centered in the
// layer's bounds. The font SIZE scales to the layer's height (a sane default
// for the foundation rung; an explicit text_size property lands when a test
// demands it). Centering: measure the glyph run for the horizontal offset, and
// use the font metrics (ascent/descent) so the text's VISUAL center — not its
// baseline — lands on the bounds' center. The glyphs are Skia's business; the
// seam handed us only a string + a color.
void SkiaLayerPainter::paint_text(const Rect& bounds, const std::string& text,
                                  uint32_t argb, float time) {
    (void)time; // text does not animate on the shader clock (yet)
    if (text.empty()) {
        return;
    }
    SkFont font;
    if (sk_sp<SkTypeface> tf = text_typeface()) {
        font.setTypeface(tf);
    }
    font.setSize(bounds.height() * 0.6f);

    sk_sp<SkTextBlob> blob =
        SkTextBlob::MakeFromText(text.c_str(), text.size(), font);
    if (!blob) {
        return;
    }

    // Center the glyph run's BOUNDS — not its baseline — on the layer's center.
    // The blob's bounds are relative to the draw origin, so shifting the origin
    // by the bounds' midpoint lands the glyph box exactly centered. (No font
    // metrics needed: the blob knows its own extent.)
    const SkRect gb = blob->bounds();
    const float cx = bounds.x() + bounds.width() / 2.0f;
    const float cy = bounds.y() + bounds.height() / 2.0f;
    const float x = cx - (gb.left() + gb.right()) / 2.0f;
    const float y = cy - (gb.top() + gb.bottom()) / 2.0f;

    SkPaint paint;
    paint.setColor(SkColorSetARGB((argb >> 24) & 0xFF, (argb >> 16) & 0xFF,
                                  (argb >> 8) & 0xFF, argb & 0xFF));
    canvas_.drawTextBlob(blob, x, y, paint);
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
                         std::optional<Rect> damage, float pixel_ratio) {
    // The seam is typed Surface&; the paint path needs the Skia canvas. Check
    // the concrete type honestly (dynamic_cast) rather than blind-casting —
    // a foreign Surface here is a contract violation, and we say so.
    auto* skia = dynamic_cast<SkiaSurface*>(&surface);
    if (!skia || !skia->canvas()) {
        std::fprintf(stderr,
                     "SkiaBackend::render: surface is not a SkiaSurface\n");
        return;
    }
    SkCanvas* canvas = skia->canvas();

    // D5h-4: DPI-aware rendering. The tree is laid out at LOGICAL size; the
    // surface is PHYSICAL (logical x pixel_ratio). Scale the canvas so the
    // logical tree maps onto the physical surface 1:1 — the compositor then
    // displays the buffer WITHOUT upscaling it (the blurry-text fix). The
    // damage region and every layer bound stay in LOGICAL coords; the scale
    // maps them. save/restore brackets the whole pass so the scale does NOT
    // accumulate across frames — the surface is retained and the canvas CTM
    // persists, so an unbalanced scale would compound every frame.
    canvas->save();
    if (pixel_ratio > 0.0f && pixel_ratio != 1.0f) {
        canvas->scale(pixel_ratio, pixel_ratio);
    }

    // D4n: drive the shared (Skia-free) Compositor through the Skia painter. The
    // damage region stays a diesel::Rect across the seam; the painter converts
    // it to an SkRect (begin_damage), so the conversion happens at the boundary.
    {
        SkiaLayerPainter painter(*canvas);
        if (damage) {
            compositor.render(root, painter, time, &*damage);
        } else {
            compositor.render(root, painter, time);
        }
    }

    canvas->restore();
}

} // namespace diesel