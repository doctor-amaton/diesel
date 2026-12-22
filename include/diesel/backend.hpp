#ifndef DIESEL_BACKEND_HPP
#define DIESEL_BACKEND_HPP

#include <diesel/feature_level.hpp>
#include <diesel/rect.hpp>

#include <cstdint>
#include <memory>
#include <optional>

namespace diesel {

class Component;

// An offscreen pixel target a Backend renders onto. The App reads pixels back
// through it and presents them to the Window — no Skia types leak past this
// interface, so a non-Skia backend implements the same contract.
class Surface {
public:
    virtual int width() const = 0;
    virtual int height() const = 0;

    /// Fill the whole surface with `argb` (0xAARRGGBB).
    virtual void clear(uint32_t argb) = 0;

    /// Read back 8-bit RGBA (N32 premultiplied) pixels, row_bytes stride.
    virtual void read_pixels(uint8_t* dst, int row_bytes) = 0;

    virtual ~Surface() = default;
};

// The backend composition seam: the point where a concrete rendering backend
// (Skia today; Vulkan / OpenGL / DirectX / Metal / Cairo / deko3d tomorrow)
// plugs into diesel. The engine composes against THIS interface, never against
// a specific backend — diesel must not marry Skia. A backend declares its
// FeatureLevel ceiling and answers supports() for feature exposure;
// make_surface/render do the work.
class Backend {
public:
    /// The highest feature tier this backend can serve.
    virtual FeatureLevel feature_level() const = 0;

    /// Can this backend serve `level`? Default: yes if level <= ceiling.
    virtual bool supports(FeatureLevel level) const {
        return level <= feature_level();
    }

    /// Create an offscreen surface of the given size (null on failure).
    virtual std::unique_ptr<Surface> make_surface(int width, int height) = 0;

    /// Render the laid-out `root` onto `surface`. `time` is the shader clock
    /// (D4e): backends serving kShader or above bind it to effect time
    /// uniforms so animations run on their own clock.
    ///
    /// D4l: `damage` is the retained/damage region — the rect the caller wants
    /// redrawn. std::nullopt (default) means "the whole surface" (a full
    /// repaint). A backend serving the retained model redraws ONLY the layers
    /// intersecting `damage` and retains the rest of the surface; the App
    /// computes `damage` as the union of the dirty/animating layers' rects.
    /// `damage` is in the tree's LOGICAL coordinates.
    ///
    /// D5h-4: `pixel_ratio` is the device scale (from the window). The tree is
    /// laid out at LOGICAL size; `surface` is PHYSICAL (logical x ratio). The
    /// backend scales the canvas by `pixel_ratio` so the logical tree maps onto
    /// the physical surface 1:1 — the compositor then displays it without
    /// upscaling (the blurry-text fix). 1.0 (default) = no scaling, logical ==
    /// physical (every pre-D5h-4 caller and headless test is undisturbed).
    virtual void render(const Component& root, Surface& surface,
                        float time = 0.0f,
                        std::optional<Rect> damage = std::nullopt,
                        float pixel_ratio = 1.0f) = 0;

    virtual ~Backend() = default;
};

} // namespace diesel

#endif // DIESEL_BACKEND_HPP