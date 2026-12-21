#ifndef DIESEL_RENDERER_HPP
#define DIESEL_RENDERER_HPP

#include "include/core/SkCanvas.h"

namespace diesel {

class Component;

// Draws a laid-out component tree onto a Skia canvas. D1b scope: a depth-
// indexed placeholder palette that proves the engine renders its tree
// offscreen; real per-component paint lands with the compositor (D2).
class Renderer {
public:
    void render(const Component& root, SkCanvas& canvas);
};

} // namespace diesel

#endif // DIESEL_RENDERER_HPP