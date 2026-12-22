// D5j-1 — the press-SPRING primitive: the seed of the AnimationRegistry.
//
// The Commander's glass button (intel-hd.png energy): a "depressed" state with
// an inner shadow that activates INSTANTLY on press, and on mouse-up SPRINGS
// back along a bezier curve. The engine had is_animating (keeps the loop
// rendering) and a shader clock (u_time), but NO per-component animated value —
// this rung adds that value and the spring curve that drives it.
//
// The contract pinned here:
//   - a fresh component is at rest (press_amount 0)
//   - press() depresses INSTANTLY (press_amount 1, no spring yet)
//   - release() starts the spring-back (springing + animating)
//   - advance_spring(t) walks the curve: 1 at the start, NON-LINEAR mid-spring
//     (a spring, not a linear fade), 0 at the end — and stops animating when
//     the spring completes (the loop can idle again)
//
// RED first: Component has no press()/release()/press_amount()/advance_spring().
#include <diesel/component.hpp>

#include <cmath>
#include <cstdio>

int main() {
    int failures = 0;
    diesel::Component c;

    // A fresh component is at rest.
    if (c.press_amount() != 0.0f) {
        std::fprintf(stderr,
                     "FAIL: fresh component should be at rest (press 0)\n");
        ++failures;
    }

    // PRESS: the depressed state activates INSTANTLY.
    c.press();
    if (c.press_amount() != 1.0f) {
        std::fprintf(stderr,
                     "FAIL: press() should set press_amount to 1 instantly\n");
        ++failures;
    }
    if (c.is_springing()) {
        std::fprintf(stderr, "FAIL: press() should not start the spring\n");
        ++failures;
    }

    // RELEASE: the spring-back begins; the component wants continuous frames.
    c.release();
    if (!c.is_springing()) {
        std::fprintf(stderr, "FAIL: release() should start the spring-back\n");
        ++failures;
    }
    if (!c.is_animating()) {
        std::fprintf(stderr,
                     "FAIL: a springing component should be animating\n");
        ++failures;
    }

    // The first tick anchors the spring's start; still fully depressed.
    const float t0 = 100.0f;
    c.advance_spring(t0);
    if (std::fabs(c.press_amount() - 1.0f) > 1e-3f) {
        std::fprintf(stderr,
                     "FAIL: at spring start press_amount should still be 1\n");
        ++failures;
    }

    // Mid-spring: the curve is NON-LINEAR (a bezier spring, not a linear fade).
    const float mid = t0 + diesel::Component::spring_duration() * 0.5f;
    c.advance_spring(mid);
    if (std::fabs(c.press_amount() - 0.5f) < 1e-3f) {
        std::fprintf(stderr,
                     "FAIL: mid-spring should NOT be linear (0.5) — it is a "
                     "spring curve\n");
        ++failures;
    }

    // After the duration: fully sprung back to rest, no longer animating.
    // Advance PAST the duration, not exactly onto it: (t0 + duration) - t0 can
    // land a hair under duration in IEEE 754 ((a+b)-a != b), so testing the
    // exact boundary is flaky. The contract is "after the duration the spring is
    // finished" — this is after it. (The real loop advances continuously and
    // never sits on the boundary; a frame past it completes the spring.)
    const float end = t0 + diesel::Component::spring_duration() + 0.01f;
    c.advance_spring(end);
    if (std::fabs(c.press_amount()) > 1e-3f) {
        std::fprintf(stderr,
                     "FAIL: after the spring duration press_amount should be 0\n");
        ++failures;
    }
    if (c.is_springing()) {
        std::fprintf(stderr, "FAIL: the spring should be finished\n");
        ++failures;
    }
    if (c.is_animating()) {
        std::fprintf(stderr,
                     "FAIL: a finished spring should stop animating\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5j_press_spring: PASS (press instant, release springs "
                    "back on a bezier curve, animating lifecycle correct)\n");
    }
    return failures == 0 ? 0 : 1;
}