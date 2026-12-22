// D5h-4 — DPI-aware rendering (the blurry-storybook fix).
//
// The window's configure reports the LOGICAL size (240x120 on this 125%-scaled
// box). If the App renders a LOGICAL-resolution buffer, the compositor UPSCALES
// it to physical (300x150) — and upscaled text is blurry. The fix: the window
// reports a pixel_ratio (device scale); the App renders the surface at PHYSICAL
// resolution (logical x ratio) and hands the ratio to the backend, which scales
// the canvas so the compositor displays the buffer 1:1. Crisp.
//
// RED first: Window has no pixel_ratio() and Backend::render takes no pixel
// ratio, so this file does not compile (the override / 5-arg call bind to
// nothing). And the App renders at LOGICAL size, so the surface would be 32x32,
// not the physical 64x64 this test demands.
#include <diesel/app.hpp>
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/rect.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>

namespace {

// A window on a 200%-scaled display: 32x32 LOGICAL content, pixel ratio 2.0.
class DpiWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}
    bool content_size(int& w, int& h) const override {
        w = 32;
        h = 32;
        return true;
    }
    float pixel_ratio() const override { return 2.0f; }
};

// Spy backend: delegates to a real SkiaBackend (real surface), RECORDING the
// surface size and the pixel ratio render received.
class DpiSpyBackend : public diesel::Backend {
public:
    diesel::FeatureLevel feature_level() const override {
        return delegate_.feature_level();
    }
    std::unique_ptr<diesel::Surface> make_surface(int w, int h) override {
        ++make_surface_calls;
        surface_w = w;
        surface_h = h;
        return delegate_.make_surface(w, h);
    }
    void render(const diesel::Component& root, diesel::Surface& surface,
                float time, std::optional<diesel::Rect> damage,
                float pixel_ratio) override {
        last_pixel_ratio = pixel_ratio;
        ++render_calls;
        delegate_.render(root, surface, time, damage, pixel_ratio);
    }

    int make_surface_calls = 0;
    int render_calls = 0;
    int surface_w = 0;
    int surface_h = 0;
    float last_pixel_ratio = 0.0f;

private:
    diesel::SkiaBackend delegate_;
};

class DpiApp : public diesel::App {
public:
    DpiApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFFFF0000u);
        root_->set_width(32.0f);
        root_->set_height(32.0f);
    }
    bool render_one_frame() { return render_frame(); }
};

} // namespace

int main() {
    int failures = 0;

    DpiWindow window;
    DpiSpyBackend backend;
    DpiApp app(&window, &backend);
    app.mount_view();
    app.render_one_frame();

    // 32x32 logical x 2.0 pixel ratio -> the surface must be PHYSICAL 64x64.
    if (backend.surface_w != 64 || backend.surface_h != 64) {
        std::fprintf(stderr,
                     "FAIL: surface is %dx%d — expected 64x64 (32 logical x "
                     "2.0 pixel ratio). The App renders at LOGICAL size; the "
                     "compositor would upscale it (blurry).\n",
                     backend.surface_w, backend.surface_h);
        ++failures;
    }
    if (backend.render_calls != 1) {
        std::fprintf(stderr, "FAIL: %d render calls, expected 1\n",
                     backend.render_calls);
        ++failures;
    }
    // The backend must RECEIVE the pixel ratio (to scale the canvas).
    if (backend.last_pixel_ratio != 2.0f) {
        std::fprintf(stderr,
                     "FAIL: render got pixel_ratio %f, expected 2.0 — the "
                     "backend cannot scale the canvas without it.\n",
                     backend.last_pixel_ratio);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5h_dpi: PASS (the App renders the surface at "
                    "PHYSICAL resolution — 32 logical x 2.0 ratio = 64x64 — "
                    "and hands the ratio to the backend)\n");
    }
    return failures == 0 ? 0 : 1;
}