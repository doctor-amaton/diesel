#ifndef DIESEL_COMPOSITOR_HPP
#define DIESEL_COMPOSITOR_HPP

#include <diesel/rect.hpp>
#include <diesel/transform.hpp>

#include <cstdint>
#include <string>

namespace diesel {

class Component;

// D4n: the multi-backend seam. diesel is multi-backend from day one — the
// compositing ALGORITHM (walk the tree, sort layers into z-order, skip layers
// outside the damage region, decide each layer's transform) is separated from
// the PAINT (how pixels actually get drawn). The Compositor is the agnostic
// pass; it knows nothing about any rendering API. The paint lives behind
// LayerPainter, which every backend implements: Skia draws on an SkCanvas,
// deko3d issues GPU commands, Cairo fills rects. One compositing walk, many
// painters — so a second backend reuses the logic instead of rewriting it, and
// no backend's types leak into the compositing path.
//
// A painter maintains its own transform/clip state (Skia's canvas save/restore
// stack today); the Compositor only says WHEN and WHAT, in the order it decided.
class LayerPainter {
public:
    virtual ~LayerPainter() = default;

    // Begin a damage render: replace the damaged region with transparent and
    // clip subsequent painting to it. Only called when a damage region is set —
    // a full render skips this (the caller already cleared the surface).
    virtual void begin_damage(const Rect& damage) = 0;

    // End the damage render, undoing begin_damage's clip/save state.
    virtual void end_damage() = 0;

    // Enter a layer: push its transform — a center-pivot affine around
    // `bounds`. Children painted before the matching pop_layer inherit it.
    // `xform` is diesel's OWN Transform; the painter converts it to its native
    // matrix (SkMatrix today). An identity transform is a no-op push.
    virtual void push_layer(const Rect& bounds, const Transform& xform) = 0;

    // Paint one layer's rect: a flat ARGB color, or `effect` (an SkSL source
    // string) compiled as the paint shader — empty effect = flat fill. `time`
    // is the shader clock, bound to a `uniform float u_time` when the effect
    // declares one, so animated effects run on their own clock. `press` is the
    // component's depression amount (D5j: the press-spring), bound to a
    // `uniform float u_press` when the effect declares one — the glass button's
    // inner shadow reads it. Both are guarded by findUniform: an effect that
    // declares neither skips both binds and renders exactly as before.
    virtual void paint_layer(const Rect& bounds, uint32_t argb,
                             const std::string& effect, float time,
                             float press) = 0;

    // D5a: paint a layer's TEXT label in `argb`, centered in `bounds`. The text
    // is backend-agnostic DATA (a string) crossing the seam; each backend renders
    // it its own way (Skia: SkFont/SkTextBlob; deko3d: its own glyph path).
    // NON-PURE with a default NO-OP — a backend with no text support simply
    // doesn't override it (text silently absent, never a link error), and the
    // Compositor only calls this when the component actually carries text. The
    // recording painter in test_d4_painter stays untouched.
    virtual void paint_text(const Rect& bounds, const std::string& text,
                            uint32_t argb, float time) {
        (void)bounds;
        (void)text;
        (void)argb;
        (void)time;
    }

    // Leave the layer, undoing push_layer's transform/save state.
    virtual void pop_layer() = 0;
};

// Composites a component tree by DRIVING a LayerPainter: z-order, damage-skip,
// transforms. Skia-free — the paint is the painter's job. (D4k made the
// Compositor the Skia paint path; D4n splits the agnostic compositing logic from
// the backend-specific paint, so the walk is reusable by every backend.)
class Compositor {
public:
    // `damage` null = a full repaint (the caller clears the surface). Non-null =
    // repaint ONLY the layers intersecting the region (the painter clears +
    // clips it) and retain the rest — the retained/damage model's core.
    void render(const Component& root, LayerPainter& painter, float time = 0.0f,
                const Rect* damage = nullptr);
};

} // namespace diesel

#endif // DIESEL_COMPOSITOR_HPP