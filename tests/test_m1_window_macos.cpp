// M1 — the macOS windowing seam, proven standalone: no App, no Skia, no
// diesel lib — just MacOSWindow against the live window server. The wayland
// test's pattern, in macOS dialect: create() false (no window server / no
// display — headless, or a session the window server refuses) is an honest
// SKIP, never a failure; a live window must answer the seam's measured
// contract — content size from its own bounds, pixel ratio from the backing
// scale, a frame accepted by present(), the event pump surviving a
// non-blocking pass and a drain.
//
// The non-Apple leg is a SKIP stub (the manifest compiles this file on every
// platform; only macOS pulls in window.mm + the frameworks).
#if defined(__APPLE__)

#include <diesel/macos_window.hpp>

#include <cstdio>
#include <vector>

int main() {
    diesel::MacOSWindow window;
    if (!window.create(64, 64)) {
        std::printf("test_m1_window_macos: SKIP (no window server / display)\n");
        return 0;
    }

    int failures = 0;

    // The window server answered: the measured pixel ratio is live (> 0).
    // This is the "the compositor responded" proof — the wayland test's
    // fractional-scale assertion, in macOS dialect.
    if (window.pixel_ratio() <= 0.0f) {
        std::fprintf(stderr, "FAIL: pixel_ratio not measured\n");
        ++failures;
    }

    // content_size reports the LIVE logical geometry — the window maps at
    // the size it was created with (points; pixel_ratio carries the scale).
    int w = 0, h = 0;
    if (!window.content_size(w, h) || w != 64 || h != 64) {
        std::fprintf(stderr, "FAIL: content_size %dx%d (want 64x64)\n", w, h);
        ++failures;
    }

    // present accepts a frame — the ARGB8888 premul buffer becomes the
    // window's image (the copy-once law: the caller's buffer dies with the
    // call, the layer keeps drawing).
    std::vector<uint32_t> px(64 * 64, 0x80FF0000u); // semi-transparent red
    if (!window.present(reinterpret_cast<const uint8_t*>(px.data()), 64, 64)) {
        std::fprintf(stderr, "FAIL: present refused the frame\n");
        ++failures;
    }

    // The event pump: a non-blocking pass and a drain, both survive. The
    // values are not asserted — a pass with nothing pending is legal (the
    // seam reports, the App decides).
    (void)window.wait_for_event(0);
    window.dispatch();

    if (failures == 0) {
        std::printf("test_m1_window_macos: PASS (pixel_ratio %.2f)\n",
                    window.pixel_ratio());
    }
    return failures ? 1 : 0;
}

#else

#include <cstdio>

int main() {
    std::printf("test_m1_window_macos: SKIP (not macOS)\n");
    return 0;
}

#endif