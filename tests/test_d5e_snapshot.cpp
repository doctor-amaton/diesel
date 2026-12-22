// D5e-2 — the ACCESSIBILITY TREE SNAPSHOT: the bridge's backend-agnostic
// input. D5e-1 put ARIA semantics ON a component; this rung collects them into
// a VALUE tree (role/label/states + hierarchy, document order) that the
// platform bridge (D5e-3: AT-SPI on Linux) consumes — the same seam law as
// TextInputEvent: no platform type crosses, the engine carries meaning, the
// bridge translates.
//
// HEADLESS (no platform, no bus) — the snapshot is plain data; runs in CI.
//
// RED first: Component has no accessible_node(), and AccessibleNode does not
// exist.
#include <diesel/component.hpp>

#include <cstdio>
#include <memory>
#include <string>

int main() {
    int failures = 0;

    // An empty tree: a root with no children snapshots to an empty node.
    {
        auto root = std::make_shared<diesel::Component>();
        auto snap = root->accessible_node();
        if (!snap.children.empty() || !snap.role.empty() ||
            !snap.label.empty() || !snap.states.empty()) {
            std::fprintf(stderr,
                         "FAIL: an empty root must snapshot to an empty node\n");
            ++failures;
        }
    }

    // A flat tree: root -> labeled textbox + disabled button. Roles, labels,
    // and states round-trip through the snapshot; an unset state reads false.
    {
        auto root = std::make_shared<diesel::Component>();
        auto field = std::make_shared<diesel::Component>();
        field->set_role("textbox");
        field->set_label("Email");
        field->set_state("editable", true);
        auto button = std::make_shared<diesel::Component>();
        button->set_role("button");
        button->set_label("Submit");
        button->set_state("disabled", true);
        root->add_child(field);
        root->add_child(button);

        auto snap = root->accessible_node();
        if (snap.children.size() != 2) {
            std::fprintf(stderr,
                         "FAIL: the snapshot must carry both children (got "
                         "%zu)\n",
                         snap.children.size());
            ++failures;
        } else {
            if (snap.children[0].role != "textbox" ||
                snap.children[0].label != "Email" ||
                !snap.children[0].state("editable") ||
                snap.children[0].state("disabled")) {
                std::fprintf(stderr,
                             "FAIL: the textbox node's semantics did not "
                             "round-trip\n");
                ++failures;
            }
            if (snap.children[1].role != "button" ||
                snap.children[1].label != "Submit" ||
                !snap.children[1].state("disabled") ||
                snap.children[1].state("editable")) {
                std::fprintf(stderr,
                             "FAIL: the button node's semantics did not "
                             "round-trip\n");
                ++failures;
            }
        }
    }

    // A NESTED tree: root -> list -> listitem. Depth is preserved (the
    // hierarchy the screen reader walks), document order within each level.
    {
        auto root = std::make_shared<diesel::Component>();
        auto list = std::make_shared<diesel::Component>();
        list->set_role("list");
        auto item = std::make_shared<diesel::Component>();
        item->set_role("listitem");
        item->set_label("First");
        list->add_child(item);
        root->add_child(list);

        auto snap = root->accessible_node();
        if (snap.children.size() != 1 || snap.children[0].role != "list" ||
            snap.children[0].children.size() != 1 ||
            snap.children[0].children[0].role != "listitem" ||
            snap.children[0].children[0].label != "First") {
            std::fprintf(stderr,
                         "FAIL: the nested hierarchy did not survive the "
                         "snapshot\n");
            ++failures;
        }
    }

    // The snapshot is a VALUE: mutating the tree after taking it does not
    // disturb the snapshot (the bridge reads a consistent picture).
    {
        auto root = std::make_shared<diesel::Component>();
        auto button = std::make_shared<diesel::Component>();
        button->set_role("button");
        root->add_child(button);
        auto snap = root->accessible_node();
        button->set_label("Late");
        button->set_role("changed");
        if (!snap.children.empty() &&
            (snap.children[0].role != "button" ||
             snap.children[0].label != "")) {
            std::fprintf(stderr,
                         "FAIL: the snapshot must be a value copy — post-"
                         "snapshot mutation leaked into it\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d5e_snapshot: PASS (the accessibility snapshot "
                    "carries the tree's ARIA semantics — roles/labels/states, "
                    "hierarchy, document order — as a backend-agnostic value)\n");
    }
    return failures == 0 ? 0 : 1;
}