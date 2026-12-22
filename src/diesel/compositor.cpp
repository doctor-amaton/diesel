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
//
// D4p-2: (ox, oy) is the WINDOW-space origin of this component's PARENT — the
// accumulated offset of every ancestor above it. Yoga reports x()/y() as
// PARENT-relative (probe-verified: a grandchild at absolute (8,8) inside a
// parent at (16,16) reports x()=8, not 24), so the window-space home of a layer
// is (ox + x(), oy + y()). Before D4p-2 the walk drew each layer at its raw
// Yoga position, so every nested layer landed at a parent-relative spot in
// window space — the pre-existing Compositor limitation this rung closes.
void draw_layer(const Component& component, LayerPainter& painter, float time,
                const Rect* damage, float ox, float oy) {
    const float wx = ox + component.x();
    const float wy = oy + component.y();
    const Rect bounds = Rect::make_xywh(wx, wy, component.width(),
                                        component.height());

    // D4l: when a damage region is set, SKIP layers that do not intersect it —
    // their pixels are retained on the persistent surface. D4p-1: the damage
    // test uses the layer's TRANSFORMED extent (painted_bounds), not its layout
    // bounds — a rotated layer paints past its layout bounds, so it must not be
    // skipped when its transformed extent intersects the damage region (the
    // region the App computes is also the transformed extent, so the two agree).
    // D4p-2: painted_bounds is PARENT-relative; translate it by the ancestor
    // offset so the skip test compares WINDOW-space extent against the WINDOW-
    // space damage region the App computed — the two live in the same space.
    const Rect painted = component.painted_bounds().translated_by(ox, oy);
    if (damage && !painted.intersects(*damage)) {
        return;
    }

    // D2b: the layer's transform is applied around its CENTER; children painted
    // before pop_layer inherit it (the painter owns the transform/clip state).
    painter.push_layer(bounds, component.transform());
    // D5j-2: the component's depression amount crosses the seam so the glass
    // shader can bind it as u_press (the inner shadow reads it). Effects with no
    // u_press ignore it — the findUniform guard in the painter skips the bind.
    painter.paint_layer(bounds, component.color(), component.effect(), time,
                        component.press_amount());
    // D5a: paint the layer's text label (if any) ON TOP of its background and
    // UNDER its children — the text is backend-agnostic data; the painter owns
    // the glyphs. The compositor only calls this when text is present, so a
    // no-op painter (no text support) is never even invoked.
    if (!component.text().empty()) {
        painter.paint_text(bounds, component.text(), component.text_color(),
                           time);
    }

    // Children sorted by z, back-to-front: higher z on top. Document order is
    // NOT the paint order — that is the whole point of a compositor.
    std::vector<std::shared_ptr<Component>> kids = component.children();
    std::sort(kids.begin(), kids.end(),
              [](const std::shared_ptr<Component>& lhs,
                  const std::shared_ptr<Component>& rhs) {
                  return lhs->z() < rhs->z();
              });
    // D4p-2: this component's window-space origin (ox + x(), oy + y()) becomes
    // the accumulation base for its children — their parent-relative Yoga
    // positions resolve against it.
    for (const auto& kid : kids) {
        draw_layer(*kid, painter, time, damage, wx, wy);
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
        draw_layer(root, painter, time, damage, 0.0f, 0.0f);
        painter.end_damage();
    } else {
        // Full render — the caller clears the surface; draw every layer.
        draw_layer(root, painter, time, nullptr, 0.0f, 0.0f);
    }
}

} // namespace diesel