#include <diesel/renderer.hpp>

#include <diesel/component.hpp>

#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"

namespace diesel {
namespace {

// D1b placeholder painting: depth-indexed palette. The compositor (D2) will
// replace this with real per-component paint.
void draw_tree(const Component& component, SkCanvas& canvas, int depth) {
    static const SkColor kPalette[] = {
        SK_ColorRED, SK_ColorGREEN, SK_ColorBLUE, SK_ColorYELLOW,
    };
    const SkColor color = kPalette[depth % 4];

    const SkRect rect =
        SkRect::MakeXYWH(component.x(), component.y(), component.width(),
                         component.height());
    SkPaint paint;
    paint.setColor(color);
    canvas.drawRect(rect, paint);

    for (const auto& child : component.children()) {
        draw_tree(*child, canvas, depth + 1);
    }
}

} // namespace

void Renderer::render(const Component& root, SkCanvas& canvas, float time) {
    (void)time; // the placeholder has no shader clock; the Compositor binds it
    draw_tree(root, canvas, 0);
}

} // namespace diesel