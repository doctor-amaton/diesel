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
    const SkRect rect =
        SkRect::MakeXYWH(component.x(), component.y(), component.width(),
                         component.height());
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
}

} // namespace

void Compositor::render(const Component& root, SkCanvas& canvas) {
    draw_layer(root, canvas);
}

} // namespace diesel