// D4 — wire the real Compositor into the App's render seam. The App renders
// through a Renderer* seam; until now that seam only ever carried the D1b
// PLACEHOLDER (a depth-indexed palette that paints root/depth-0 RED by luck).
// Here the Compositor — the real painter (z-order, per-component color, SkSL
// effects, transforms) — is injected through the SAME seam. Proof: a GREEN root
// must come out GREEN. The placeholder would paint it RED (palette[0]); only the
// Compositor paints the component's actual color.
//
// RED first: Compositor is not yet a Renderer, so `&compositor` cannot convert
// to the App's Renderer* — the seam does not accept the real painter yet. (And
// even if it did, the App would still render the placeholder, not green.)
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/compositor.hpp>
#include <diesel/window.hpp>

#include "include/core/SkColor.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

// Captures the presented pixel buffer so we can inspect what ACTUALLY painted.
class CapturingWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t* pixels, int w, int h) override {
        pixels_.assign(pixels, pixels + static_cast<size_t>(w) * h * 4);
        return true;
    }
    void dispatch() override {}
    std::vector<uint8_t> pixels_;
};

// One opaque GREEN root filling the 64x64 content. The Compositor paints its
// real color (green); the placeholder would paint palette[0] (red).
class GreenApp : public diesel::App {
public:
    GreenApp(diesel::Window* w, diesel::Renderer* r) : App(w, r) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF00FF00u); // opaque green — the component's real color
        root_->set_width(64.0f);
        root_->set_height(64.0f);
    }
};

int main() {
    int failures = 0;

    CapturingWindow window;
    diesel::Compositor compositor; // the REAL painter...
    GreenApp app(&window, &compositor); // ...injected through the Renderer* seam
    app.set_content_size(64, 64);
    app.set_max_frames(1);
    app.run();

    if (window.pixels_.empty()) {
        std::fprintf(stderr, "FAIL: nothing was presented\n");
        return 1;
    }

    // Pixel (32,32) is the center of the 64x64 green root. The presented buffer
    // is N32Premul (same layout test_d1_skia reads back), so reinterpret as
    // uint32_t and use the SkColor channel accessors.
    const auto* row = reinterpret_cast<const uint32_t*>(window.pixels_.data());
    const uint32_t px = row[32 * 64 + 32];

    // GREEN proves the Compositor painted the component's real color. RED would
    // mean the placeholder still owns the seam.
    if (SkColorGetG(px) != 255 || SkColorGetR(px) != 0 || SkColorGetB(px) != 0) {
        std::fprintf(stderr,
                     "FAIL: center pixel is not green (R=%u G=%u B=%u) — the App "
                     "rendered the placeholder, not the Compositor's real color\n",
                     SkColorGetR(px), SkColorGetG(px), SkColorGetB(px));
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_realrender: PASS (App painted real content through "
                    "the Compositor seam: root green, not the placeholder red)\n");
    }
    return failures == 0 ? 0 : 1;
}