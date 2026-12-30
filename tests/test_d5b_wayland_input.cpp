#if !defined(__linux__)
#include <cstdio>

int main() {
    std::printf("test_d5b_wayland_input: SKIP (not Linux — Wayland backend)\n");
    return 0;
}

#else
// D5b-3 — the REAL Wayland input binding: wl_seat -> wl_keyboard + wl_pointer.
// D5b-1/D5b-2 pinned the backend-agnostic seam with a FAKE window; this rung
// wires the real compositor's seat into that seam. Until now WaylandWindow
// bound registry -> compositor/shm/wm_base/output but NEVER bound wl_seat, so
// there was no keyboard and no pointer — diesel was deaf and blind.
//
// This is a platform test: it needs a live Wayland compositor. When
// WAYLAND_DISPLAY is unset (headless CI) it skips honestly; when a compositor
// is present it asserts the seat/keyboard/pointer are actually bound.
//
// What is testable from a client: we cannot INJECT a key press or click (input
// flows compositor -> client, never client -> client), so the honest contract
// is STRUCTURAL — after create()+dispatch() the wl_seat is bound and BOTH
// wl_keyboard and wl_pointer were created (their listeners attached in the same
// code path). input_bound() reports exactly that. End-to-end delivery (a real
// event reaching a handler) is proven by the fake-window seam tests (D5b-1/2)
// and the App dispatch rung (D5b-4).
#include <diesel/wayland_window.hpp>

#include <cstdio>
#include <cstdlib>

int main() {
    if (std::getenv("WAYLAND_DISPLAY") == nullptr) {
        std::printf("test_d5b_wayland_input: SKIP (no Wayland compositor on "
                    "WAYLAND_DISPLAY)\n");
        return 0;
    }

    int failures = 0;

    diesel::WaylandWindow window;
    if (!window.create(64, 64)) {
        std::fprintf(stderr, "FAIL: could not create the Wayland window\n");
        return 1;
    }
    // Drain the registry round-trip so the seat capabilities event (and the
    // keyboard/pointer it spawns) arrive.
    window.dispatch();

    // The binding ASSERTED: wl_seat bound, wl_keyboard + wl_pointer created.
    if (!window.input_bound()) {
        std::fprintf(stderr,
                     "FAIL: wl_seat/wl_keyboard/wl_pointer were not bound — "
                     "the seat input binding did not land\n");
        ++failures;
    }

    // Registering handlers through the seam must not disturb the binding (the
    // overrides store the handlers; the listeners invoke them later).
    window.set_key_handler([](const diesel::KeyEvent&) {});
    window.set_pointer_handler([](const diesel::PointerEvent&) {});
    if (!window.input_bound()) {
        std::fprintf(stderr,
                     "FAIL: registering handlers broke the input binding\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5b_wayland_input: PASS (wl_seat bound; wl_keyboard "
                    "+ wl_pointer created and listeners attached — real "
                    "compositor input can now reach the seam)\n");
    }
    return failures == 0 ? 0 : 1;
}
#endif
