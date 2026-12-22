#ifndef DIESEL_SKIA_BACKEND_HPP
#define DIESEL_SKIA_BACKEND_HPP

#include <diesel/backend.hpp>
#include <diesel/compositor.hpp> // LayerPainter — the paint half of the seam

#include "include/core/SkCanvas.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSurface.h"

#include <string>

namespace diesel {

// A Skia-backed Surface: wraps an sk_sp<SkSurface>. Skia types live HERE and
// only here — the generic seam (backend.hpp / feature_level.hpp) stays
// Skia-free, so a consumer targeting a non-Skia backend never inherits Skia.
class SkiaSurface : public Surface {
public:
    explicit SkiaSurface(sk_sp<SkSurface> surface);

    int width() const override;
    int height() const override;
    void clear(uint32_t argb) override;
    void read_pixels(uint8_t* dst, int row_bytes) override;

    /// Direct access to the underlying canvas (the paint path's handle).
    SkCanvas* canvas() const;

private:
    sk_sp<SkSurface> surface_;
};

// D4n: the Skia LayerPainter — the backend-specific PAINT half of the
// compositing seam. The shared (Skia-free) Compositor decides WHICH layers to
// paint, in what order, with what transform; this painter draws them on an
// SkCanvas: SkPaint fills, SkMatrix for the center-pivot transform, SkRuntimeEffect
// for SkSL, kSrc for the damage-region clear. It holds only a canvas reference;
// the Compositor drives it. A deko3d backend implements LayerPainter the same
// way and reuses the Compositor's walk — that is the multi-backend contract.
class SkiaLayerPainter : public LayerPainter {
public:
    explicit SkiaLayerPainter(SkCanvas& canvas) : canvas_(canvas) {}

    void begin_damage(const Rect& damage) override;
    void end_damage() override;
    void push_layer(const Rect& bounds, const Transform& xform) override;
    void paint_layer(const Rect& bounds, uint32_t argb,
                     const std::string& effect, float time,
                     float press) override;
    // D5a: draw the layer's text label — SkFont + SkTextBlob, centered in the
    // layer's bounds. Skia's glyph path lives HERE (the backend-specific half);
    // the seam carries only the text string + color.
    void paint_text(const Rect& bounds, const std::string& text,
                    uint32_t argb, float time) override;
    void pop_layer() override;

private:
    SkCanvas& canvas_;
};

// The current highest-tier backend: Skia. feature_level() = kRuntimeShader —
// runtime SKSL is the CEILING of diesel's feature scale, not its floor. Every
// lower tier (flat fills, transforms, static shaders) is a subset this backend
// also serves; lower-tier backends (Cairo, deko3d, ...) implement the same
// seam without ever touching these Skia types.
class SkiaBackend : public Backend {
public:
    FeatureLevel feature_level() const override {
        return FeatureLevel::kRuntimeShader;
    }

    std::unique_ptr<Surface> make_surface(int width, int height) override;
    // D5h-4: pixel_ratio scales the canvas so the LOGICAL tree maps onto the
    // PHYSICAL surface 1:1 (the blurry-text fix). 1.0 = no scaling.
    void render(const Component& root, Surface& surface, float time = 0.0f,
                std::optional<Rect> damage = std::nullopt,
                float pixel_ratio = 1.0f) override;
};

} // namespace diesel

#endif // DIESEL_SKIA_BACKEND_HPP