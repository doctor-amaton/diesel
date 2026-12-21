#include <diesel/compositor.hpp>

#include <diesel/component.hpp>

#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"

#include <algorithm>
#include <vector>

namespace diesel {
namespace {

void draw_layer(const Component& component, SkCanvas& canvas) {
    const float x = component.x();
    const float y = component.y();
    const float w = component.width();
    const float h = component.height();

    canvas.save();

    // D2b: apply the layer's transform around its CENTER. The pattern
    // translate(c) -> concat(M) -> translate(-c) maps the pivot (c) to itself
    // and transforms everything else around it. Children drawn inside this
    // save/restore inherit the transform, matching CSS model transforms.
    const SkMatrix& transform = component.transform();
    if (!transform.isIdentity()) {
        const float cx = x + w / 2.0f;
        const float cy = y + h / 2.0f;
        canvas.translate(cx, cy);
        canvas.concat(transform);
        canvas.translate(-cx, -cy);
    }

    const SkRect rect = SkRect::MakeXYWH(x, y, w, h);
    const uint32_t argb = component.color();
    SkPaint paint;
    paint.setColor(SkColorSetARGB((argb >> 24) & 0xFF, (argb >> 16) & 0xFF,
                                  (argb >> 8) & 0xFF, argb & 0xFF));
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
        draw_layer(*kid, canvas);
    }

    canvas.restore();
}

} // namespace

void Compositor::render(const Component& root, SkCanvas& canvas) {
    draw_layer(root, canvas);
}

} // namespace diesel