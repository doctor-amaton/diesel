// D4n: the backend-agnostic COMPOSITING PASS. This file walks the component
// tree, sorts layers into z-order, skips layers outside the damage region, and
// drives a LayerPainter. It includes NO backend headers — every pixel operation
// goes through the painter, so this walk is reusable by any backend (Skia,
// deko3d, Cairo, ...). The Skia-specific paint lives in the Skia backend's
// LayerPainter implementation.
#include <diesel/compositor.hpp>

#include <diesel/component.hpp>

#include <algorithm>
#include <memory>
#include <vector>

namespace diesel {
namespace {

// The agnostic walk: z-order, damage-skip, transform decisions. `painter`
// receives every paint decision; nothing here touches a backend's types.
void draw_layer(const Component& component, LayerPainter& painter, float time,
                const Rect* damage) {
    const Rect bounds = Rect::make_xywh(component.x(), component.y(),
                                        component.width(), component.height());

    // D4l: when a damage region is set, SKIP layers that do not intersect it —
    // their pixels are retained on the persistent surface. D4p-1: the damage
    // test uses the layer's TRANSFORMED extent (painted_bounds), not its layout
    // bounds — a rotated layer paints past its layout bounds, so it must not be
    // skipped when its transformed extent intersects the damage region (the
    // region the App computes is also the transformed extent, so the two agree).
    if (damage && !component.painted_bounds().intersects(*damage)) {
        return;
    }

    // D2b: the layer's transform is applied around its CENTER; children painted
    // before pop_layer inherit it (the painter owns the transform/clip state).
    painter.push_layer(bounds, component.transform());
    painter.paint_layer(bounds, component.color(), component.effect(), time);

    // Children sorted by z, back-to-front: higher z on top. Document order is
    // NOT the paint order — that is the whole point of a compositor.
    std::vector<std::shared_ptr<Component>> kids = component.children();
    std::sort(kids.begin(), kids.end(),
              [](const std::shared_ptr<Component>& lhs,
                  const std::shared_ptr<Component>& rhs) {
                  return lhs->z() < rhs->z();
              });
    for (const auto& kid : kids) {
        draw_layer(*kid, painter, time, damage);
    }

    painter.pop_layer();
}

} // namespace

void Compositor::render(const Component& root, LayerPainter& painter, float time,
                        const Rect* damage) {
    if (damage) {
        // D4l: damage render — the painter clears + clips to the damaged region;
        // only the layers intersecting it are repainted. Everything outside is
        // retained.
        painter.begin_damage(*damage);
        draw_layer(root, painter, time, damage);
        painter.end_damage();
    } else {
        // Full render — the caller clears the surface; draw every layer.
        draw_layer(root, painter, time, nullptr);
    }
}

} // namespace diesel