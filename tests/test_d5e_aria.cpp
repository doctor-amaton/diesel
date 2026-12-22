// D5e-1 — ARIA-style ACCESSIBILITY semantics on Component: role, label, named
// states. The first rung of D5e (accessibility / screen reading): the engine
// CARRIES the semantics; the platform bridge (D5e-3: AT-SPI on Linux) will
// consume them. Until now a Component had no accessible identity — a screen
// reader looking at a diesel window saw nothing but rects.
//
// HEADLESS (no platform, no bus) — accessibility metadata is plain data, so
// this runs in CI.
//
// RED first: Component has no set_role/set_label/set_state.
#include <diesel/component.hpp>

#include <cstdio>
#include <string>

int main() {
    int failures = 0;

    // Defaults: a fresh component carries NO ARIA semantics — no role, no
    // label, no states (an unset state reads false).
    {
        diesel::Component c;
        if (!c.role().empty() || !c.label().empty() || c.state("anything") ||
            !c.states().empty()) {
            std::fprintf(stderr,
                         "FAIL: a fresh component must carry no ARIA semantics\n");
            ++failures;
        }
    }

    // The Carb text-input shape: a labeled textbox with named states.
    {
        diesel::Component c;
        c.set_role("textbox");
        c.set_label("Email address");
        c.set_state("editable", true);
        c.set_state("multiline", false);
        c.set_state("required", true);
        if (c.role() != "textbox" || c.label() != "Email address" ||
            !c.state("editable") || c.state("multiline") ||
            !c.state("required")) {
            std::fprintf(stderr,
                         "FAIL: role/label/states did not round-trip\n");
            ++failures;
        }
        // An unset state reads false — the map lookup is total.
        if (c.state("nonexistent")) {
            std::fprintf(stderr,
                         "FAIL: an unset state must read false\n");
            ++failures;
        }
    }

    // States are last-write-wins (a state can be cleared by setting false).
    {
        diesel::Component c;
        c.set_state("checked", true);
        c.set_state("checked", false);
        if (c.state("checked")) {
            std::fprintf(stderr,
                         "FAIL: setting a state false must clear it\n");
            ++failures;
        }
    }

    // The states() map reflects what was set (the bridge's input).
    {
        diesel::Component c;
        c.set_state("editable", true);
        c.set_state("disabled", true);
        if (c.states().size() != 2) {
            std::fprintf(stderr,
                         "FAIL: states() must reflect the set states (got %zu)\n",
                         c.states().size());
            ++failures;
        }
    }

    // Accessibility metadata is NOT paint: the setters do NOT mark dirty (the
    // ARIA shape is consumed by the platform bridge, not the painter).
    {
        diesel::Component c;
        c.clear_dirty();
        c.set_role("button");
        c.set_label("Submit");
        c.set_state("disabled", true);
        if (c.is_dirty()) {
            std::fprintf(stderr,
                         "FAIL: ARIA setters must not mark the component dirty "
                         "(accessibility is not paint)\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d5e_aria: PASS (a component carries ARIA-style "
                    "role/label/named states — defaults empty, last-write-wins, "
                    "and NOT paint (no dirty marking))\n");
    }
    return failures == 0 ? 0 : 1;
}