// D4k — the backend abstraction rung: diesel must NOT marry Skia. FeatureLevel
// exposes the capability tiers; Backend is the composition seam every rendering
// backend plugs into; SkiaBackend is the current highest-tier implementation —
// runtime SKSL is the CEILING of the feature scale, not its only path.
//
// This test proves the seam headlessly: tier ordering, the Skia ceiling,
// supports() gating (a flat-fill backend cannot serve transforms or runtime
// shaders), and an end-to-end render THROUGH the seam (GREEN root -> GREEN
// pixel) — the seam must PAINT, not just have vocabulary.
//
// RED first: diesel/feature_level.hpp, diesel/backend.hpp, and
// diesel/skia_backend.hpp do not exist — the seam has no vocabulary yet, so
// every include and type below fails to compile.
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/feature_level.hpp>
#include <diesel/skia_backend.hpp>

#include "include/core/SkColor.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

// A minimal Surface for the fake backend: holds its size, fills with a
// sentinel color. Never rendered through in this test (gating only), but
// functional so the fake is honest about its contract.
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
    uint32_t fill_ = 0xFF0000FFu; // sentinel blue
};

// The "no Skia here" case: a backend at the LOWEST tier. It declares kFlatFill
// and serves nothing above it.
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

} // namespace

int main() {
    int failures = 0;
    using diesel::FeatureLevel;

    // 1. The tiers are ordered ascending: flat fill < transform < shader <
    //    runtime shader. (enum class relational operators compare values.)
    if (!(FeatureLevel::kFlatFill < FeatureLevel::kTransform) ||
        !(FeatureLevel::kTransform < FeatureLevel::kShader) ||
        !(FeatureLevel::kShader < FeatureLevel::kRuntimeShader)) {
        std::fprintf(stderr, "FAIL: FeatureLevel tiers are not ordered\n");
        ++failures;
    }

    // 2. SkiaBackend IS the ceiling: it serves the top tier and everything
    //    below it. SKSL is diesel's highest feature set — not its only one.
    {
        diesel::SkiaBackend skia;
        if (skia.feature_level() != FeatureLevel::kRuntimeShader) {
            std::fprintf(stderr,
                         "FAIL: SkiaBackend should be kRuntimeShader (the "
                         "ceiling), got a lower tier\n");
            ++failures;
        }
        if (!skia.supports(FeatureLevel::kRuntimeShader) ||
            !skia.supports(FeatureLevel::kShader) ||
            !skia.supports(FeatureLevel::kTransform) ||
            !skia.supports(FeatureLevel::kFlatFill)) {
            std::fprintf(stderr,
                         "FAIL: SkiaBackend should support every tier up to "
                         "its ceiling\n");
            ++failures;
        }
    }

    // 3. Gating: the flat-fill backend CANNOT serve transforms or runtime
    //    shaders. supports() is the feature exposure — consumers ask BEFORE
    //    they use, and the backend never overclaims.
    {
        FlatFillBackend flat;
        if (!flat.supports(FeatureLevel::kFlatFill)) {
            std::fprintf(stderr,
                         "FAIL: flat backend should support its own tier\n");
            ++failures;
        }
        if (flat.supports(FeatureLevel::kTransform) ||
            flat.supports(FeatureLevel::kShader) ||
            flat.supports(FeatureLevel::kRuntimeShader)) {
            std::fprintf(stderr,
                         "FAIL: flat backend must NOT claim higher tiers\n");
            ++failures;
        }
    }

    // 4. End-to-end through the seam: a GREEN root rendered by SkiaBackend via
    //    make_surface + render + read_pixels comes out GREEN. This proves the
    //    seam DELEGATES to the real paint path (the Compositor), not just that
    //    the vocabulary exists.
    {
        diesel::SkiaBackend skia;
        auto surface = skia.make_surface(64, 64);
        if (!surface) {
            std::fprintf(stderr,
                         "FAIL: SkiaBackend::make_surface returned null\n");
            return 1;
        }
        surface->clear(0); // transparent backdrop

        auto root = std::make_shared<diesel::Component>();
        root->set_color(0xFF00FF00u); // opaque green — the component's color
        root->set_width(64.0f);
        root->set_height(64.0f);
        root->layout(64.0f, 64.0f);

        skia.render(*root, *surface, 0.0f);

        std::vector<uint8_t> px(64 * 64 * 4);
        surface->read_pixels(px.data(), 64 * 4);
        const auto* row = reinterpret_cast<const uint32_t*>(px.data());
        const uint32_t center = row[32 * 64 + 32];

        // N32Premul, opaque green: R=0 G=255 B=0 A=255.
        if (SkColorGetR(center) != 0 || SkColorGetG(center) != 255 ||
            SkColorGetB(center) != 0 || SkColorGetA(center) != 255) {
            std::fprintf(stderr,
                         "FAIL: seam rendered R=%u G=%u B=%u A=%u at center — "
                         "expected opaque green (the seam is not delegating to "
                         "the real paint path)\n",
                         SkColorGetR(center), SkColorGetG(center),
                         SkColorGetB(center), SkColorGetA(center));
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_backend: PASS (FeatureLevel tiers ordered, "
                    "SkiaBackend = ceiling, supports() gates lower backends, "
                    "seam renders green end-to-end)\n");
    }
    return failures == 0 ? 0 : 1;
}