#if !defined(__linux__)
#include <cstdio>

int main() {
    std::printf("test_d5d_ime_wayland: SKIP (not Linux — Wayland backend)\n");
    return 0;
}

#else
// D5d-2 — the REAL Wayland IME binding: zwp_text_input_manager_v3 ->
// zwp_text_input_v3. D5d-1 pinned the backend-agnostic seam with a FAKE
// window; this rung wires the compositor's text-input manager into that seam.
//
// This is a platform test: it needs a live Wayland compositor. When
// WAYLAND_DISPLAY is unset (headless CI) it skips honestly. When a compositor
// is present but does NOT advertise zwp_text_input_manager_v3, it ALSO skips —
// the protocol is optional (desktop compositors that own no virtual keyboard
// need not provide it), and a test must not fail on a missing global. When the
// manager IS advertised, the binding is ASSERTED: after create()+dispatch() a
// zwp_text_input_v3 object exists for the seat (its 9-slot listener attached in
// the same code path). text_input_bound() reports exactly that.
//
// What is testable from a client: we cannot INJECT a preedit/commit (text input
// flows compositor -> client, never client -> client), so the honest contract
// is STRUCTURAL — the same law as test_d5b_wayland_input. End-to-end delivery
// (a real composition event reaching a handler) is proven by the fake-window
// seam test (D5d-1) and the routing rung (D5d-3).
#include <diesel/wayland_window.hpp>

#include <cstdio>
#include <cstdlib>

int main() {
    if (std::getenv("WAYLAND_DISPLAY") == nullptr) {
        std::printf("test_d5d_ime_wayland: SKIP (no Wayland compositor on "
                    "WAYLAND_DISPLAY)\n");
        return 0;
    }

    int failures = 0;

    diesel::WaylandWindow window;
    if (!window.create(64, 64)) {
        std::fprintf(stderr, "FAIL: could not create the Wayland window\n");
        return 1;
    }
    // Drain the registry round-trip so the text-input manager global (and the
    // zwp_text_input_v3 it spawns for the seat) arrive.
    window.dispatch();

    if (!window.text_input_supported()) {
        // Honest skip: the compositor offers no zwp_text_input_manager_v3.
        // The binding cannot be asserted where the protocol is absent.
        std::printf("test_d5d_ime_wayland: SKIP (compositor does not advertise "
                    "zwp_text_input_manager_v3)\n");
        return 0;
    }

    // The binding ASSERTED: manager advertised -> zwp_text_input_v3 created
    // for the seat with its listener attached.
    if (!window.text_input_bound()) {
        std::fprintf(stderr,
                     "FAIL: zwp_text_input_manager_v3 is advertised but "
                     "zwp_text_input_v3 was not created — the IME binding "
                     "did not land\n");
        ++failures;
    }

    // Registering handlers through the seam must not disturb the binding (the
    // override stores the handler; the listeners invoke it later).
    window.set_text_input_handler([](const diesel::TextInputEvent&) {});
    if (!window.text_input_bound()) {
        std::fprintf(stderr,
                     "FAIL: registering the text-input handler broke the "
                     "IME binding\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5d_ime_wayland: PASS (zwp_text_input_manager_v3 "
                    "bound; zwp_text_input_v3 created for the seat with its "
                    "listener attached — real compositor IME input can now "
                    "reach the seam)\n");
    }
    return failures == 0 ? 0 : 1;
}
#endif
