#if !defined(__linux__)
#include <cstdio>

int main() {
    std::printf("test_d4_window: SKIP (not Linux — Wayland backend)\n");
    return 0;
}

#else
// D4 — the first real display: a hand-rolled Wayland window presents the
// compositor's offscreen buffer. Transparency is ASSERTED, not assumed: the
// layer is semi-transparent (alpha 0x80), the buffer format is ARGB8888
// (per-pixel alpha), and DPI is MEASURED from wl_output, never hardcoded.
//
// This is a platform test: it needs a live Wayland compositor. When
// WAYLAND_DISPLAY is unset (headless CI) it skips honestly rather than
// false-failing; when a compositor is present it asserts for real.
//
// RED first: diesel/wayland_window.hpp does not exist.
#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/skia_backend.hpp> // SkiaLayerPainter — the Skia paint half
#include <diesel/wayland_window.hpp>

#include "include/core/SkCanvas.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

#include <wayland-client.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

int main() {
    if (std::getenv("WAYLAND_DISPLAY") == nullptr) {
        std::printf("test_d4_window: SKIP (no Wayland compositor on "
                    "WAYLAND_DISPLAY)\n");
        return 0;
    }

    int failures = 0;

    // A semi-transparent red layer (alpha 0x80) rendered offscreen through the
    // compositor — the buffer the window will present.
    auto root = std::make_shared<diesel::Component>();
    root->set_color(0x80FF0000u); // semi-transparent red
    root->set_width(64.0f);
    root->set_height(64.0f);
    root->layout(64.0f, 64.0f);

    const auto info = SkImageInfo::MakeN32Premul(64, 64);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        std::fprintf(stderr, "FAIL: could not create Skia raster surface\n");
        return 1;
    }
    surface->getCanvas()->clear(SK_ColorTRANSPARENT);
    diesel::Compositor compositor;
    diesel::SkiaLayerPainter painter(*surface->getCanvas());
    compositor.render(*root, painter);

    std::vector<uint8_t> pixels(static_cast<size_t>(64) * 64 * 4);
    surface->readPixels(info, pixels.data(), 64 * 4, 0, 0);

    // Create the window and present the offscreen buffer.
    diesel::WaylandWindow window;
    if (!window.create(64, 64)) {
        std::fprintf(stderr, "FAIL: could not create the Wayland window\n");
        return 1;
    }
    if (!window.present(pixels.data(), 64, 64)) {
        std::fprintf(stderr, "FAIL: could not present the offscreen buffer\n");
        return 1;
    }
    window.dispatch(); // drain configure/ping so the surface is live

    // Transparency ASSERTED: the buffer carries per-pixel alpha (ARGB8888).
    if (window.buffer_format() != WL_SHM_FORMAT_ARGB8888) {
        std::fprintf(stderr, "FAIL: buffer format is not ARGB8888 "
                             "(transparency not asserted)\n");
        ++failures;
    }
    // DPI MEASURED from wl_output — must be a plausible positive number.
    if (window.dpi() <= 0.0f) {
        std::fprintf(stderr, "FAIL: DPI was not measured (<= 0)\n");
        ++failures;
    }

    // Fractional scale MEASURED from wp_fractional_scale_v1 — the numerator of a
    // fraction with denominator 120 (125% = 150/120). This is the END USER's
    // runtime setting, never hardcoded. Assert it was actually read (> 0); the
    // PASS line prints the measured value so it can be eyeballed against the
    // user's actual scaling.
    const float fscale = window.fractional_scale();
    if (fscale <= 0.0f) {
        std::fprintf(stderr, "FAIL: fractional scale was not measured (<= 0)\n");
        ++failures;
    }

    // Refresh rate MEASURED from wl_output's current mode — the END USER's panel
    // rate in Hz, never hardcoded (the same "read the end user's value" law).
    // The frame loop paces to this. Assert it was actually read (> 0); the PASS
    // line prints it so it can be eyeballed against the user's actual panel.
    const float refresh = window.refresh_rate();
    if (refresh <= 0.0f) {
        std::fprintf(stderr, "FAIL: refresh rate was not measured (<= 0)\n");
        ++failures;
    }

    // Content size MEASURED from xdg_toplevel's configure event — the surface
    // size the compositor actually gave the window. D4m: the configure handler
    // used to DISCARD it (unnamed params); now it is captured and reported.
    // Assert it was read (> 0); the PASS line prints it so it can be eyeballed.
    int cfg_w = 0;
    int cfg_h = 0;
    window.content_size(cfg_w, cfg_h);
    if (cfg_w <= 0 || cfg_h <= 0) {
        std::fprintf(stderr,
                     "FAIL: content size was not measured from configure "
                     "(%dx%d)\n",
                     cfg_w, cfg_h);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_window: PASS (transparent window presented the "
                    "offscreen buffer, DPI + fractional scale + refresh + "
                    "content size measured; fractional scale = %.4f, refresh = "
                    "%.1f Hz, content = %dx%d)\n",
                    fscale, refresh, cfg_w, cfg_h);
    }
    return failures == 0 ? 0 : 1;
}
#endif
