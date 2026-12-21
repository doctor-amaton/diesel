// D1 (layout-first) — the engine core's foundation: a component tree that lays
// out through Yoga. RED test: this fails to compile until diesel::Component
// exists, then asserts Yoga actually *computes* layout (flex-grow fills the
// remaining space; stretch fills the cross axis) rather than just echoing the
// sizes we set.
//
// House pattern: self-contained main(), 0 on success, nonzero on failure.
#include <diesel/component.hpp>

#include <cmath>
#include <cstdio>
#include <memory>

namespace {
bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }
} // namespace

int main() {
    int failures = 0;

    // Root laid out at 800x600, default column direction.
    auto root = std::make_shared<diesel::Component>();
    root->layout(800.0f, 600.0f);

    if (!near(root->width(), 800.0f) || !near(root->height(), 600.0f)) {
        std::fprintf(stderr, "FAIL: root bounds (%f,%f) != (800,600)\n",
                     root->width(), root->height());
        ++failures;
    }

    // Child A grows to fill the space Child B does not take; Child B is fixed.
    auto child_a = std::make_shared<diesel::Component>();
    child_a->set_flex_grow(1.0f);
    auto child_b = std::make_shared<diesel::Component>();
    child_b->set_height(100.0f);

    root->add_child(child_a);
    root->add_child(child_b);
    root->layout(800.0f, 600.0f);

    // Column: A at top, grows to 600-100 = 500 tall; stretch makes both 800 wide.
    if (!near(child_a->x(), 0.0f) || !near(child_a->y(), 0.0f) ||
        !near(child_a->width(), 800.0f) || !near(child_a->height(), 500.0f)) {
        std::fprintf(stderr,
                     "FAIL: child_a bounds (%f,%f,%f,%f) != (0,0,800,500)\n",
                     child_a->x(), child_a->y(), child_a->width(),
                     child_a->height());
        ++failures;
    }
    if (!near(child_b->x(), 0.0f) || !near(child_b->y(), 500.0f) ||
        !near(child_b->width(), 800.0f) || !near(child_b->height(), 100.0f)) {
        std::fprintf(stderr,
                     "FAIL: child_b bounds (%f,%f,%f,%f) != (0,500,800,100)\n",
                     child_b->x(), child_b->y(), child_b->width(),
                     child_b->height());
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d1_layout: PASS (yoga computed flex-grow + stretch)\n");
    }
    return failures == 0 ? 0 : 1;
}