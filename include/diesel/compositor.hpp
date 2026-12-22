#ifndef DIESEL_COMPOSITOR_HPP
#define DIESEL_COMPOSITOR_HPP

#include <diesel/renderer.hpp>

#include "include/core/SkCanvas.h"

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
// D4: Compositor IS-A Renderer — the real paint implementation injected through
// the App's Renderer* seam (the base class's default render is the D1b
// placeholder). render() overrides the seam's virtual and binds the shader
// clock to u_time.
class Compositor : public Renderer {
public:
    void render(const Component& root, SkCanvas& canvas,
                float time = 0.0f) override;
};

} // namespace diesel

#endif // DIESEL_COMPOSITOR_HPP