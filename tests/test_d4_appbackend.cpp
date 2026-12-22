// D4k-2 — the App composes against the Backend seam: inject a SkiaBackend with
// NO Renderer at all, run one frame, and a GREEN root must come out GREEN
// through the window. The App is backend-agnostic — it talks to Backend, never
// to a specific backend. And feature gating is ENFORCED: a flat-fill backend
// handed a tree that demands transforms must REFUSE honestly (present nothing),
// not silently paint a degraded frame.
//
// RED first: App has no set_backend() and no backend path in render_frame —
// the calls fail to compile, and a backend-only app would present nothing even
// if it did.
#include <diesel/app.hpp>
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/transform.hpp>
#include <diesel/window.hpp>

#include "include/core/SkColor.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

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

// A minimal Surface for the fake backend: functional, never really painted.
class FlatSurface : public diesel::Surface {
public:
    FlatSurface(int w, int h) : w_(w), h_(h) {}
    int width() const override { return w_; }
    int height() const override { return h_; }
    void clear(uint32_t argb) override { fill_ = argb; }
    void read_pixels(uint8_t* dst, int row_bytes) override {
        for (int y = 0; y < h_; ++y) {
            uint32_t* row = reinterpret_cast<uint32_t*>(dst + y * row_bytes);
            for (int x = 0; x < w_; ++x) {
                row[x] = fill_;
            }
        }
    }

private:
    int w_;
    int h_;
    uint32_t fill_ = 0xFF0000FFu;
};

// The "no Skia here" case: lowest tier, serves nothing above kFlatFill.
class FlatFillBackend : public diesel::Backend {
public:
    diesel::FeatureLevel feature_level() const override {
        return diesel::FeatureLevel::kFlatFill;
    }
    std::unique_ptr<diesel::Surface> make_surface(int w, int h) override {
        return std::make_unique<FlatSurface>(w, h);
    }
    void render(const diesel::Component&, diesel::Surface&, float,
                std::optional<diesel::Rect>, float) override {}
};

// One opaque GREEN root filling the content. Demands only kFlatFill.
class GreenApp : public diesel::App {
public:
    GreenApp(diesel::Window* w) : App(w, nullptr) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF00FF00u);
        root_->set_width(64.0f);
        root_->set_height(64.0f);
    }
};

// Blue backdrop + a 40x40 red layer rotated 45 degrees — demands kTransform.
class TransformedApp : public diesel::App {
public:
    TransformedApp(diesel::Window* w) : App(w, nullptr) {}
    void mount_view() override {
        auto root = std::make_shared<diesel::Component>();
        root->set_color(0xFF0000FFu);

        auto comp = std::make_shared<diesel::Component>();
        comp->set_color(0xFFFF0000u);
        comp->set_absolute_position(12.0f, 12.0f);
        comp->set_width(40.0f);
        comp->set_height(40.0f);
        comp->set_transform(diesel::Transform::make_rotate(45.0f));
        root->add_child(comp);
        root_ = root;
    }
};

// Root with a runtime SkSL effect — demands kRuntimeShader (the ceiling).
class EffectApp : public diesel::App {
public:
    EffectApp(diesel::Window* w) : App(w, nullptr) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_width(64.0f);
        root_->set_height(64.0f);
        root_->set_effect("uniform float u_time; half4 main() "
                          "{ return half4(1, 0, 0, 1); }");
    }
};

} // namespace

int main() {
    int failures = 0;
    using diesel::FeatureLevel;

    // 1. Backend-only rendering: SkiaBackend injected, NO Renderer at all.
    //    GREEN root -> GREEN pixel through the window.
    {
        CapturingWindow window;
        diesel::SkiaBackend backend;
        GreenApp app(&window);
        app.set_backend(&backend);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        app.run();

        if (window.pixels_.empty()) {
            std::fprintf(stderr,
                         "FAIL: backend-only app presented nothing — the App "
                         "does not render through the Backend seam yet\n");
            ++failures;
        } else {
            const auto* row =
                reinterpret_cast<const uint32_t*>(window.pixels_.data());
            const uint32_t center = row[32 * 64 + 32];
            if (SkColorGetR(center) != 0 || SkColorGetG(center) != 255 ||
                SkColorGetB(center) != 0) {
                std::fprintf(stderr,
                             "FAIL: backend-only app center is R=%u G=%u "
                             "B=%u, expected green\n",
                             SkColorGetR(center), SkColorGetG(center),
                             SkColorGetB(center));
                ++failures;
            }
        }
    }

    // 2. Feature gating ENFORCED: a flat-fill backend handed a transform tree
    //    must refuse honestly — nothing presented, not a degraded frame.
    {
        CapturingWindow window;
        FlatFillBackend backend; // kFlatFill — cannot serve transforms
        TransformedApp app(&window);
        app.set_backend(&backend);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        app.run();

        if (!window.pixels_.empty()) {
            std::fprintf(stderr,
                         "FAIL: flat-fill backend rendered a transform tree it "
                         "cannot serve — gating is not enforced\n");
            ++failures;
        }
    }

    // 3. required_feature_level() reports what the tree DEMANDS: flat tree ->
    //    kFlatFill; transform tree -> kTransform; effect tree -> kRuntimeShader.
    {
        GreenApp flat_app(nullptr);
        flat_app.mount_view();
        if (flat_app.required_feature_level() != FeatureLevel::kFlatFill) {
            std::fprintf(stderr,
                         "FAIL: flat tree should demand kFlatFill\n");
            ++failures;
        }

        TransformedApp xform_app(nullptr);
        xform_app.mount_view();
        if (xform_app.required_feature_level() != FeatureLevel::kTransform) {
            std::fprintf(stderr,
                         "FAIL: transform tree should demand kTransform\n");
            ++failures;
        }

        EffectApp effect_app(nullptr);
        effect_app.mount_view();
        if (effect_app.required_feature_level() !=
            FeatureLevel::kRuntimeShader) {
            std::fprintf(stderr,
                         "FAIL: runtime-effect tree should demand "
                         "kRuntimeShader\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_appbackend: PASS (App renders backend-only "
                    "through the seam, gating refuses unservable trees, "
                    "required_feature_level reports the demand)\n");
    }
    return failures == 0 ? 0 : 1;
}