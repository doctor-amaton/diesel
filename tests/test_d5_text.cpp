// D5a — text rendering: a component carries TEXT, and the compositor PAINTS it.
// Until D5a diesel painted flat rects only — no labels, no glyphs. This is the
// foundation every Carb component (button, text input, list) sits on, so it
// lands first on the ladder.
//
// Proof by CONTRAST (the house pattern — the control pins the proof):
//   a black backdrop + a label carrying white text "W"  -> bright glyph pixels;
//   the SAME label WITHOUT text                          -> stays dark.
// If text were not painted, both would be dark and the first assertion fails;
// if something painted that shouldn't, the control fails.
//
// RED: Component has no set_text/text_color; LayerPainter has no paint_text.
// This file does not compile until the seam + the component property exist.
#include <diesel/app.hpp>
#include <diesel/backend.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include "include/core/SkColor.h"

#include <algorithm>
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

// A black root + a label child. `with_text` toggles the text so the test can
// contrast "text painted" against "nothing painted". The label is transparent so
// the black backdrop shows through; only the glyphs should be bright.
class TextApp : public diesel::App {
public:
    TextApp(diesel::Window* w, diesel::Backend* b, bool with_text)
        : App(w, b), with_text_(with_text) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF000000u); // opaque black backdrop
        root_->set_width(64.0f);
        root_->set_height(64.0f);

        auto label = std::make_shared<diesel::Component>();
        label->set_color(0x00000000u); // transparent — the backdrop shows through
        label->set_absolute_position(0.0f, 0.0f);
        label->set_width(64.0f);
        label->set_height(64.0f);
        label->set_text_color(0xFFFFFFFFu); // white glyphs
        if (with_text_) {
            label->set_text("W"); // thick, unmistakable strokes
        }
        root_->add_child(label);
    }

private:
    bool with_text_;
};

// The brightest single channel value anywhere in the presented buffer. White
// glyphs on black push this to ~255; an all-black frame keeps it at 0.
int max_channel(const std::vector<uint8_t>& px) {
    int m = 0;
    const size_t count = px.size() / 4;
    const auto* words = reinterpret_cast<const uint32_t*>(px.data());
    for (size_t i = 0; i < count; ++i) {
        const uint32_t p = words[i];
        m = std::max(m, static_cast<int>(SkColorGetR(p)));
        m = std::max(m, static_cast<int>(SkColorGetG(p)));
        m = std::max(m, static_cast<int>(SkColorGetB(p)));
    }
    return m;
}

} // namespace

int main() {
    int failures = 0;

    // ---- WITH text: bright glyph pixels must appear (white on black). ----
    {
        CapturingWindow window;
        diesel::SkiaBackend backend;
        TextApp app(&window, &backend, true);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        app.run();

        if (window.pixels_.empty()) {
            std::fprintf(stderr, "FAIL: nothing was presented\n");
            ++failures;
        } else {
            const int bright = max_channel(window.pixels_);
            if (bright <= 128) {
                std::fprintf(stderr,
                             "FAIL: with text, max channel is %d (expected >128) "
                             "— the component's text was NOT painted; diesel "
                             "still draws flat rects only\n",
                             bright);
                ++failures;
            }
        }
    }

    // ---- WITHOUT text (the control): the frame must stay dark. This pins that
    // the bright pixels above come from the TEXT, not from something else. ----
    {
        CapturingWindow window;
        diesel::SkiaBackend backend;
        TextApp app(&window, &backend, false);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        app.run();

        if (!window.pixels_.empty()) {
            const int bright = max_channel(window.pixels_);
            if (bright > 128) {
                std::fprintf(stderr,
                             "FAIL: without text, max channel is %d (expected "
                             "<=128) — something painted that shouldn't have\n",
                             bright);
                ++failures;
            }
        }
    }

    if (failures == 0) {
        std::printf("test_d5_text: PASS (a component carries text and the "
                     "compositor paints it — bright glyphs with text, dark "
                     "without; the control pins the proof)\n");
    }
    return failures == 0 ? 0 : 1;
}