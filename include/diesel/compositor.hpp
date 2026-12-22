#ifndef DIESEL_COMPOSITOR_HPP
#define DIESEL_COMPOSITOR_HPP

#include "include/core/SkCanvas.h"
#include "include/core/SkRect.h"

namespace diesel {

class Component;

// Composites a component tree onto a Skia canvas in Z-ORDER, not document
// order: each layer's children are sorted by z and painted back-to-front.
// D2a scope: layer tree + z-order + per-layer paint. 3D transforms and SkSL
// per-layer effects land in later D2 rungs.
//
// D4: `time` is the SHADER CLOCK. Effects that declare `uniform float u_time`
// are bound with it each render, so a pulsing/animating effect keeps moving on
// its own clock even while the logic re-render (dirty/event-driven) is parked.
// Two clocks, deliberately separate: the shader clock advances every frame;
// the logic clock only advances when something is dirty. Defaults to 0.0f so
// static (time-less) effects and existing callers are undisturbed.
//
// D4k: the Compositor is the Skia PAINT PATH — it composes a component tree
// onto a Skia canvas with per-layer color, transforms, and SkSL effects. It is
// no longer a Renderer (that seam is retired); SkiaBackend composes it and
// hands it the canvas.
//
// D4l: `damage` is the retained/damage region. nullptr (default) = a full
// repaint (the caller clears the surface). A non-null rect = redraw ONLY the
// layers intersecting it (clearing that region first) and RETAIN the rest of
// the surface — the retained/damage model's core.
class Compositor {
public:
    void render(const Component& root, SkCanvas& canvas, float time = 0.0f,
                const SkRect* damage = nullptr);
};

} // namespace diesel

#endif // DIESEL_COMPOSITOR_HPP