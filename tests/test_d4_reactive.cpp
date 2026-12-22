// D4g — Component as Subscriber: the reactive bridge. A component observes a
// Signal (a "prop"); when the prop changes, Component::notify() fires and marks
// the component dirty — "update a prop and that triggers your repaint." An
// UNCHANGED set must NOT dirty it (the unchanged-value guard from D4f carries
// through). This is the minimal wiring: Computed/Prop/RenderScheduler lanes are
// deferred to the post-ladder MVVM rung.
//
// LIFETIME LAW (the raw-pointer hazard, demonstrated honestly): observers are
// raw non-owning pointers, mitigated by ~Subscriber -> unregisterFromAll(). A
// component must therefore be DESTROYED BEFORE the signal it observes, so it can
// unregister while the signal is still alive. Each block below declares the
// signal FIRST, the component SECOND — destruction then runs component-first,
// safely. Get this order wrong and you have a dangling observer (UB).
//
// RED first: Component does not yet extend Subscriber and has no observe(), so
// the test fails to compile — the reactive bridge is not wired.
#include <diesel/component.hpp>
#include <diesel/signal.hpp>

#include <cstdio>
#include <memory>

int main() {
    int failures = 0;

    // 1. A prop change marks the component dirty.
    {
        diesel::Signal<int> prop(0); // signal FIRST (outlives the component)
        auto comp = std::make_shared<diesel::Component>();
        comp->clear_dirty(); // fresh components start dirty; start clean to prove
                             // the prop change is what dirties it
        comp->observe(prop); // subscribe: prop change -> notify() -> mark_dirty

        prop.set(1); // changed -> notify -> dirty
        if (!comp->is_dirty()) {
            std::fprintf(stderr,
                         "FAIL: prop change did not mark the component dirty — "
                         "Component::notify() is not wired to mark_dirty\n");
            ++failures;
        }
    }

    // 2. An UNCHANGED set does not dirty it (no wasted repaint).
    {
        diesel::Signal<int> prop(5); // signal FIRST
        auto comp = std::make_shared<diesel::Component>();
        comp->clear_dirty();
        comp->observe(prop);

        prop.set(5); // same value -> no notify -> stays clean
        if (comp->is_dirty()) {
            std::fprintf(stderr,
                         "FAIL: unchanged prop set dirtied the component — the "
                         "unchanged-value guard did not carry through\n");
            ++failures;
        }
        prop.set(6); // now it changes -> dirty
        if (!comp->is_dirty()) {
            std::fprintf(stderr,
                         "FAIL: changed prop set did not dirty the component\n");
            ++failures;
        }
    }

    // 3. The component IS a Subscriber (the interface the loop/scheduler will
    //    use to wake on reactivity). The upcast compiling proves the inheritance.
    {
        diesel::Signal<int> prop(0); // signal FIRST
        auto comp = std::make_shared<diesel::Component>();
        diesel::Subscriber* as_sub = comp.get(); // valid upcast: Component : Subscriber
        (void)as_sub;
        comp->observe(prop);
        prop.set(1);
        if (!comp->is_dirty()) {
            std::fprintf(stderr,
                         "FAIL: component did not react through the Subscriber "
                         "interface\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_reactive: PASS (Component is a Subscriber: prop "
                    "change -> notify -> dirty; unchanged set stays clean)\n");
    }
    return failures == 0 ? 0 : 1;
}