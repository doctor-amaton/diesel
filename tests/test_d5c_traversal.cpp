// D5c-2 — TAB-INDEXING + focus traversal: focus moves between the FOCUSABLE
// components of the tree in document order. D5c-1 gave a component focus and
// routed keys to it; this rung gives the App a way to MOVE focus — the mechanism
// every tab-indexed form rides on.
//
// Scope (kept minimal and honest): this delivers focusable components +
// focus_next()/focus_previous() traversal (document order, wrapping). The literal
// TAB KEY binding is a deliberate REFINEMENT, not here: it needs a backend-neutral
// key code (D5b-3 passes raw evdev codes) and modifier state for Shift-Tab (the
// KeyEvent seam carries neither). The traversal mechanism is the foundation the
// Tab binding will call.
//
// HEADLESS (a minimal fake window + SkiaBackend), so it runs in CI.
//
// RED first: Component has no set_focusable, App has no focus_next/focus_previous/
// focused().
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <memory>

// A minimal fake window — the traversal test needs no input delivery, just a
// window the frame loop can create/present/dispatch against.
class NullWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}
};

// A minimal app: a 64x64 root with THREE focusable children (a, b, c) in
// document order. mount_view() focuses `a` to start.
class TraversalApp : public diesel::App {
public:
    TraversalApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}

    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_width(64.0f);
        root_->set_height(64.0f);

        a_ = std::make_shared<diesel::Component>();
        a_->set_width(64.0f);
        a_->set_height(20.0f);
        a_->set_focusable(true);

        b_ = std::make_shared<diesel::Component>();
        b_->set_width(64.0f);
        b_->set_height(20.0f);
        b_->set_focusable(true);

        c_ = std::make_shared<diesel::Component>();
        c_->set_width(64.0f);
        c_->set_height(20.0f);
        c_->set_focusable(true);

        root_->add_child(a_);
        root_->add_child(b_);
        root_->add_child(c_);

        focus(a_); // D5c-1: start focused on the first
    }

    std::shared_ptr<diesel::Component> a_, b_, c_;
};

int main() {
    int failures = 0;

    NullWindow window;
    diesel::SkiaBackend backend;
    TraversalApp app(&window, &backend);
    app.set_content_size(64, 64);
    app.set_max_frames(1);
    app.run(); // mounts the tree; focus starts on a

    // The initial focus is the component mount_view focused.
    if (app.focused() != app.a_) {
        std::fprintf(stderr, "FAIL: initial focus is not `a`\n");
        ++failures;
    }

    // focus_next walks the focusable components in DOCUMENT order: a -> b -> c.
    app.focus_next();
    if (app.focused() != app.b_) {
        std::fprintf(stderr, "FAIL: focus_next did not move a -> b\n");
        ++failures;
    }
    app.focus_next();
    if (app.focused() != app.c_) {
        std::fprintf(stderr, "FAIL: focus_next did not move b -> c\n");
        ++failures;
    }

    // focus_next WRAPS from the last focusable back to the first.
    app.focus_next();
    if (app.focused() != app.a_) {
        std::fprintf(stderr, "FAIL: focus_next did not wrap c -> a\n");
        ++failures;
    }

    // focus_previous walks back (and wraps the other way): a -> c.
    app.focus_previous();
    if (app.focused() != app.c_) {
        std::fprintf(stderr, "FAIL: focus_previous did not wrap a -> c\n");
        ++failures;
    }
    app.focus_previous();
    if (app.focused() != app.b_) {
        std::fprintf(stderr, "FAIL: focus_previous did not move c -> b\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5c_traversal: PASS (focus walks the focusable "
                    "components in document order and wraps both ways — the "
                    "tab-index mechanism)\n");
    }
    return failures == 0 ? 0 : 1;
}