#ifndef DIESEL_RENDERER_HPP
#define DIESEL_RENDERER_HPP

#include "include/core/SkCanvas.h"

namespace diesel {

class Component;

// Draws a laid-out component tree onto a Skia canvas. This is the App's render
// seam: VIRTUAL so any renderer can be injected through it — the D1b placeholder
// below (a depth-indexed palette) or the real Compositor (z-order, per-component
// color, SkSL effects, transforms). `time` is the shader clock (D4e): the
// Compositor binds it to u_time so effects animate on their own clock; the
// placeholder ignores it. Defaults to 0.0f so existing 2-arg callers are
// undisturbed.
class Renderer {
public:
    virtual void render(const Component& root, SkCanvas& canvas,
                        float time = 0.0f);
    virtual ~Renderer() = default;
};

} // namespace diesel

#endif // DIESEL_RENDERER_HPP