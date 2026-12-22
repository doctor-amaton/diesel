// D4k — the Skia backend: diesel's current highest-tier Backend implementation.
// It COMPOSES the Compositor (the paint path) rather than duplicating it: the
// backend seam delegates painting to the same z-order/transform/SKSL machinery
// the Renderer seam carried, so every pixel test stays meaningful while the
// engine now talks to a backend-agnostic interface.
#include <diesel/skia_backend.hpp>

#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/rect.hpp>

#include "include/core/SkCanvas.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"

#include <cstdio>
#include <utility>

namespace diesel {
namespace {

// The paint path: the Compositor IS the Skia paint implementation (z-order,
// per-layer color, transforms, SKSL effects, u_time clock). Stateful paint
// state lives in the tree, not here, so one shared instance serves all
// renders.
Compositor compositor;

} // namespace

SkiaSurface::SkiaSurface(sk_sp<SkSurface> surface)
    : surface_(std::move(surface)) {}

int SkiaSurface::width() const { return surface_->width(); }

int SkiaSurface::height() const { return surface_->height(); }

void SkiaSurface::clear(uint32_t argb) {
    surface_->getCanvas()->clear(argb);
}

void SkiaSurface::read_pixels(uint8_t* dst, int row_bytes) {
    const auto info =
        SkImageInfo::MakeN32Premul(surface_->width(), surface_->height());
    surface_->readPixels(info, dst, row_bytes, 0, 0);
}

SkCanvas* SkiaSurface::canvas() const { return surface_->getCanvas(); }

std::unique_ptr<Surface> SkiaBackend::make_surface(int width, int height) {
    const auto info = SkImageInfo::MakeN32Premul(width, height);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        return nullptr; // allocation failed — honest null, not a crash
    }
    return std::make_unique<SkiaSurface>(std::move(surface));
}

void SkiaBackend::render(const Component& root, Surface& surface, float time,
                         std::optional<Rect> damage) {
    // The seam is typed Surface&; the paint path needs the Skia canvas. Check
    // the concrete type honestly (dynamic_cast) rather than blind-casting —
    // a foreign Surface here is a contract violation, and we say so.
    auto* skia = dynamic_cast<SkiaSurface*>(&surface);
    if (!skia || !skia->canvas()) {
        std::fprintf(stderr,
                     "SkiaBackend::render: surface is not a SkiaSurface\n");
        return;
    }
    if (damage) {
        // D4l: convert diesel's Rect to Skia's rect AT the boundary — the seam
        // stays Skia-free; the conversion happens here, once.
        const SkRect sk_damage =
            SkRect::MakeXYWH(damage->x(), damage->y(), damage->width(),
                             damage->height());
        compositor.render(root, *skia->canvas(), time, &sk_damage);
    } else {
        compositor.render(root, *skia->canvas(), time);
    }
}

} // namespace diesel