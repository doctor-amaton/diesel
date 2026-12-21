#ifndef DIESEL_COMPOSITOR_HPP
#define DIESEL_COMPOSITOR_HPP

#include "include/core/SkCanvas.h"

namespace diesel {

class Component;

// Composites a component tree onto a Skia canvas in Z-ORDER, not document
// order: each layer's children are sorted by z and painted back-to-front.
// D2a scope: layer tree + z-order + per-layer paint. 3D transforms and SkSL
// per-layer effects land in later D2 rungs.
class Compositor {
public:
    void render(const Component& root, SkCanvas& canvas);
};

} // namespace diesel

#endif // DIESEL_COMPOSITOR_HPP