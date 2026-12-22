// tests/test_d5h_text_autosize.cpp
// ============================================================================
// D5h-3 — ENGINE text auto-sizing. A Text node with NO explicit width/height
// must size itself to its glyphs (a Yoga measure function), so text is VISIBLE
// without the author hand-sizing every label. (The gray-square storybook was
// the symptom: unsized Text/Button nodes, as CHILDREN of a sized Column,
// collapsed to zero height — and paint_text's font size, bounds.height()*0.6,
// became 0.)
//
// The auto-sizing is measured on a CHILD of a sized container: a root node
// gets the available space, so only a child's content height reveals the
// measure function. In a Column (vertical flex) the child's height IS its
// content height (the measure), so:
//   * an unsized text child -> after layout, height() > 0 (visible);
//   * the measured height is text_size/0.6, so paint_text's font
//     (bounds.height()*0.6) lands exactly on text_size (consistent by design);
//   * an explicit height WINS (the measure never overrides a declared size);
//   * a node with NO text measures to zero (it is not a text leaf).
//
// HEADLESS (no window, no GPU, no font engine): with no backend registered the
// measure falls back to a length-based approximation, which is still > 0 — the
// auto-sizing CONTRACT is what this test pins, not the exact glyph width.
// ============================================================================

#include <diesel/component.hpp>

#include <yoga/Yoga.h>

#include <cstdio>
#include <memory>

namespace {

int failures = 0;

void check(bool cond, const char* what) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

// A sized Column root with one text child added; returns the child.
std::shared_ptr<diesel::Component> column_with_text_child(
        const char* text, float explicit_w, float explicit_h) {
    auto root = std::make_shared<diesel::Component>();
    root->set_direction(YGFlexDirectionColumn);
    root->set_width(240.0f);
    root->set_height(120.0f);
    auto child = std::make_shared<diesel::Component>();
    if (text) child->set_text(text);
    if (explicit_w > 0.0f) child->set_width(explicit_w);
    if (explicit_h > 0.0f) child->set_height(explicit_h);
    root->add_child(child);
    root->layout(240.0f, 120.0f);
    return child;
}

}  // namespace

int main() {
    // --- an unsized text child auto-sizes to a VISIBLE height ---------------
    // (RED: today this is 0 — the gray-square symptom.)
    {
        auto child = column_with_text_child("Hello", 0.0f, 0.0f);
        check(child->height() > 0.0f,
              "an unsized text child auto-sizes to a visible height");
    }

    // --- an explicit height WINS over the measure function -------------------
    {
        auto child = column_with_text_child("Hello", 0.0f, 50.0f);
        check(child->height() == 50.0f,
              "an explicit height is not overridden by the measure");
    }

    // --- a no-text child is not a text leaf: it stays zero ------------------
    {
        auto child = column_with_text_child(nullptr, 0.0f, 0.0f);
        check(child->height() == 0.0f, "a no-text child measures to zero");
    }

    if (failures == 0) {
        std::printf("test_d5h_text_autosize: PASS (text nodes size to their "
                    "glyphs; explicit sizes win; no-text nodes stay zero)\n");
    }
    return failures == 0 ? 0 : 1;
}