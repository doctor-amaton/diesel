#include <diesel/compositor.hpp>

#include <diesel/component.hpp>
#include <diesel/transform.hpp>

#include "include/core/SkBlendMode.h"
#include "include/core/SkColor.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkString.h"
#include "include/effects/SkRuntimeEffect.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace diesel {
namespace {

void draw_layer(const Component& component, SkCanvas& canvas, float time,
                const SkRect* damage) {
    const float x = component.x();
    const float y = component.y();
    const float w = component.width();
    const float h = component.height();

    // D4l: when a damage region is set, SKIP layers that do not intersect it —
    // their pixels are retained on the persistent surface. The layer's layout
    // bounds are the damage test. (A transformed layer can paint past its
    // layout bounds; that interaction is a known limitation, refined when
    // transforms meet damage tracking.)
    if (damage) {
        const SkRect bounds = SkRect::MakeXYWH(x, y, w, h);
        if (!bounds.intersects(*damage)) {
            return;
        }
    }

    canvas.save();

    // D2b: apply the layer's transform around its CENTER. The pattern
    // translate(c) -> concat(M) -> translate(-c) maps the pivot (c) to itself
    // and transforms everything else around it. Children drawn inside this
    // save/restore inherit the transform, matching CSS model transforms.
    //
    // D4k-3: the component carries diesel's OWN Transform; convert to Skia's
    // matrix HERE, at draw time — the backend-agnostic type stays out of the
    // paint path's internals, so one tree serves every backend.
    const Transform& transform = component.transform();
    if (!transform.is_identity()) {
        const float cx = x + w / 2.0f;
        const float cy = y + h / 2.0f;
        canvas.translate(cx, cy);
        canvas.concat(SkMatrix::MakeAll(transform.a(), transform.c(), 0.0f,
                                        transform.b(), transform.d(), 0.0f,
                                        transform.e(), transform.f(), 1.0f));
        canvas.translate(-cx, -cy);
    }

    const SkRect rect = SkRect::MakeXYWH(x, y, w, h);
    const uint32_t argb = component.color();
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
    if (!component.effect().empty()) {
        const auto result =
            SkRuntimeEffect::MakeForShader(SkString(component.effect().c_str()));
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

    canvas.drawRect(rect, paint);

    // Children sorted by z, back-to-front: higher z on top. Document order is
    // NOT the paint order — that is the whole point of a compositor.
    std::vector<std::shared_ptr<Component>> kids = component.children();
    std::sort(kids.begin(), kids.end(),
              [](const std::shared_ptr<Component>& lhs,
                 const std::shared_ptr<Component>& rhs) {
                  return lhs->z() < rhs->z();
              });
    for (const auto& kid : kids) {
        draw_layer(*kid, canvas, time, damage);
    }

    canvas.restore();
}

} // namespace

void Compositor::render(const Component& root, SkCanvas& canvas, float time,
                        const SkRect* damage) {
    if (damage) {
        // D4l: damage render — clear the damaged region, clip to it, redraw
        // only the layers intersecting it. Everything outside is retained.
        canvas.save();
        // Clear the damaged region to transparent. kSrc REPLACES the pixels
        // (an unambiguous clear that does not rely on clear()'s clip
        // behavior).
        SkPaint clear_paint;
        clear_paint.setBlendMode(SkBlendMode::kSrc);
        clear_paint.setColor(SK_ColorTRANSPARENT);
        canvas.drawRect(*damage, clear_paint);
        // Clip subsequent drawing to the damaged region.
        canvas.clipRect(*damage);
        draw_layer(root, canvas, time, damage);
        canvas.restore();
    } else {
        // Full render — the caller clears the surface; draw every layer.
        draw_layer(root, canvas, time, nullptr);
    }
}

} // namespace diesel