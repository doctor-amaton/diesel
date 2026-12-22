// tests/test_d5i_children.cpp
// ============================================================================
// D5i — the CHILD-REMOVAL primitive: Component::clear_children().
//
// The storybook shell (D5i-2) swaps the canvas content when a sidebar row is
// clicked: it must REMOVE the previously-mounted story root and mount the new
// one, WITHOUT rebuilding the whole tree. Rebuilding root_ inside a pointer
// handler would destroy the handler's own row mid-walk (the old tree's refcount
// drops to zero while dispatch_pointer_tree still references it) — a dangling
// reference. A clean clear_children() keeps the canvas's identity and swaps only
// its children, which is safe (the canvas is a SIBLING subtree of the row being
// clicked, already visited by the hit-test walk).
//
// The contract this test pins:
//   * clear_children() empties children() AND detaches every child from the
//     Yoga tree (YGNodeGetChildCount agrees — the two trees never desync),
//   * it marks the component dirty (structure changed -> re-layout/re-render),
//   * layout() after a clear is well-defined (an empty container lays out),
//   * add_child() after a clear works, INCLUDING re-adding a child that was
//     just removed (the Yoga node was cleanly orphaned, not leaked/double-owned).
//
// HEADLESS (no window, no GPU).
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

std::shared_ptr<diesel::Component> make_leaf(const char* label) {
    auto leaf = std::make_shared<diesel::Component>();
    leaf->set_text(label);
    return leaf;
}

}  // namespace

int main() {
    // --- a parent with three children ---------------------------------------
    auto parent = std::make_shared<diesel::Component>();
    parent->set_direction(YGFlexDirectionColumn);
    auto a = make_leaf("a");
    auto b = make_leaf("b");
    auto c = make_leaf("c");
    parent->add_child(a);
    parent->add_child(b);
    parent->add_child(c);

    check(parent->children().size() == 3, "three children added");
    check(YGNodeGetChildCount(parent->yoga_node()) == 3,
          "the Yoga tree mirrors three children");

    parent->layout(100.0f, 100.0f);
    check(a->y() < b->y() && b->y() < c->y(),
          "the children stack vertically before the clear");

    // --- clear_children() empties BOTH trees and marks dirty ----------------
    parent->clear_dirty();
    parent->clear_children();
    check(parent->children().empty(), "clear_children() empties children()");
    check(YGNodeGetChildCount(parent->yoga_node()) == 0,
          "clear_children() detaches every child from the Yoga tree");
    check(parent->is_dirty(), "clear_children() marks the component dirty");

    // --- layout of an empty container is well-defined -----------------------
    parent->layout(100.0f, 100.0f); // must not crash, must not assert
    check(parent->width() == 100.0f && parent->height() == 100.0f,
          "an emptied container still lays out at the available size");

    // --- add_child after a clear works --------------------------------------
    auto d = make_leaf("d");
    parent->add_child(d);
    check(parent->children().size() == 1, "add_child after clear yields one child");
    check(parent->children()[0] == d, "the re-added child is the one added");
    check(YGNodeGetChildCount(parent->yoga_node()) == 1,
          "the Yoga tree mirrors the single child again");

    // --- re-adding a REMOVED child is clean (orphaned, not double-owned) ----
    parent->clear_children();
    parent->add_child(a); // 'a' was removed two clears ago; still alive here
    check(parent->children().size() == 1, "a removed child can be re-added");
    check(parent->children()[0] == a, "the re-added child is 'a'");
    check(YGNodeGetChildCount(parent->yoga_node()) == 1,
          "re-adding does not duplicate the Yoga child");
    parent->layout(100.0f, 100.0f);
    check(a->height() > 0.0f, "the re-added child lays out (auto-sized text)");

    if (failures == 0) {
        std::printf("test_d5i_children: PASS (clear_children() empties both "
                    "trees, marks dirty, and keeps layout well-defined; removed "
                    "children re-add cleanly)\n");
    }
    return failures == 0 ? 0 : 1;
}