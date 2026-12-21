// D4 retained-mode frame loop — dirty tracking (the "pulse" foundation).
// Retained mode re-renders only DIRTY components, triggered by events (Gregory's
// tick-is-not-the-frame principle: the pulse advances state, the heartbeat pushes
// pixels — never weld them). The foundation: Component tracks a dirty flag. A
// fresh component is dirty (it needs its first render); property setters mark it
// dirty; the renderer clears it after painting. (The real dirty driver will be
// the signal-based reactive system, post-ladder MVVM; until then setters mark
// explicitly.)
//
// RED first: Component has no is_dirty()/clear_dirty(), and setters don't mark.
#include <diesel/component.hpp>

#include <cstdio>

int main() {
    int failures = 0;
    diesel::Component c;

    // A fresh component has never been rendered -> it starts dirty.
    if (!c.is_dirty()) {
        std::fprintf(stderr, "FAIL: fresh component should start dirty\n");
        ++failures;
    }

    // The renderer clears the flag after painting.
    c.clear_dirty();
    if (c.is_dirty()) {
        std::fprintf(stderr,
                     "FAIL: clear_dirty() should make the component clean\n");
        ++failures;
    }

    // A property change marks it dirty again (it needs re-rendering).
    c.set_width(100.0f);
    if (!c.is_dirty()) {
        std::fprintf(stderr, "FAIL: set_width() should mark the component dirty\n");
        ++failures;
    }

    c.clear_dirty();
    c.set_color(0xFF0000FFu);
    if (!c.is_dirty()) {
        std::fprintf(stderr, "FAIL: set_color() should mark the component dirty\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d4_dirty: PASS (Component tracks dirtiness: fresh = "
                    "dirty, setters mark dirty, clear_dirty cleans)\n");
    }
    return failures == 0 ? 0 : 1;
}