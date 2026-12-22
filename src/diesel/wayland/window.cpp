// D4 — the hand-rolled Wayland window: diesel's first real display.
//
// This is a from-scratch Wayland client. No libwayland-egl, no toolkit, no
// xdg-shell "helper" library — just the raw protocol, because the whole point
// of D4 is to own the windowing. The transparency contract is structural: the
// surface is backed by a wl_shm buffer in WL_SHM_FORMAT_ARGB8888 (per-pixel
// alpha), and DPI is MEASURED from wl_output's physical size (mm) and current
// mode (px) — never hardcoded.
//
// All Wayland state hides behind a pimpl so the public header stays free of
// wayland includes; consumers of diesel never inherit the platform coupling.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE // memfd_create lives behind __USE_GNU in <sys/mman.h>
#endif

#include <diesel/wayland_window.hpp>

#include <wayland-client.h>
#include "xdg-shell.h"
#include "fractional-scale-v1.h"
#include "text-input-unstable-v3.h"

#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace diesel {

// ---------------------------------------------------------------------------
// Impl: every piece of Wayland state the window owns.
// ---------------------------------------------------------------------------
struct WaylandWindowImpl {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;

    // Bound globals.
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    xdg_wm_base* wm_base = nullptr;
    wl_output* output = nullptr;

    // Fractional scale (wp_fractional_scale_manager_v1 -> wp_fractional_scale_v1).
    // Optional: bound only if the compositor offers the protocol.
    wp_fractional_scale_manager_v1* fractional_scale_manager = nullptr;
    wp_fractional_scale_v1* fractional_scale_obj = nullptr;
    uint32_t preferred_scale_raw = 0; // numerator; denominator is 120 per protocol
    float fractional_scale_val = 0.0f; // preferred_scale_raw / 120

    // The toplevel surface chain: wl_surface -> xdg_surface -> xdg_toplevel.
    wl_surface* surface = nullptr;
    xdg_surface* xdg_surf = nullptr;
    xdg_toplevel* toplevel = nullptr;

    // The presented buffer and its backing shm pool + fd.
    wl_buffer* buffer = nullptr;
    wl_shm_pool* pool = nullptr;
    int pixel_fd = -1;

    // Measured output geometry (mm) and current mode (px), for DPI.
    int32_t phys_w_mm = 0;
    int32_t phys_h_mm = 0;
    int32_t mode_w = 0;
    int32_t mode_h = 0;
    int32_t mode_refresh_millihz = 0; // current mode's refresh (millihertz)
    float dpi = 0.0f;

    // The content size the compositor configured for this surface, from
    // xdg_toplevel.configure. A change here is a RESIZE event. configured stays
    // false until a configure with a positive size arrives.
    int32_t configured_w = 0;
    int32_t configured_h = 0;
    bool configured = false;

    // The wl_shm format in use — ARGB8888 carries per-pixel alpha.
    uint32_t format = WL_SHM_FORMAT_ARGB8888;

    // D5b: the input path. wl_seat is bound from the registry; its capabilities
    // event spawns wl_keyboard + wl_pointer (created only when the seat offers
    // the capability). The free-function listeners feed the seam by invoking the
    // registered handlers.
    wl_seat* seat = nullptr;
    wl_keyboard* keyboard = nullptr;
    wl_pointer* pointer = nullptr;

    // The handlers registered via the Window seam (set_key_handler /
    // set_pointer_handler store here; the wl_keyboard/wl_pointer listeners call
    // them when a real event arrives). Empty = no handler = event dropped.
    std::function<void(const KeyEvent&)> key_handler;
    std::function<void(const PointerEvent&)> pointer_handler;

    // D5h-3: the close-request handler (set_close_handler stores here; the
    // xdg_toplevel.close listener invokes it). Empty = no handler = the close
    // request is dropped (the window stays up — the hostage situation).
    std::function<void()> close_handler;

    // D5d-2: the IME text-input path. The manager is bound from the registry; a
    // zwp_text_input_v3 object is created for the SEAT (get_text_input takes a
    // wl_seat, not a surface). Its listeners feed the seam by invoking the
    // registered text-input handler. Empty handler = event dropped.
    zwp_text_input_manager_v3* text_input_manager = nullptr;
    zwp_text_input_v3* text_input = nullptr;
    std::function<void(const TextInputEvent&)> text_input_handler;

    // Last pointer position in surface-local coordinates, tracked from
    // wl_pointer.motion/enter. A wl_pointer.button event carries NO position (the
    // protocol says "the location of the click is given by the last motion"), so
    // the button handler reads these.
    double last_pointer_x = 0.0;
    double last_pointer_y = 0.0;

    ~WaylandWindowImpl() {
        if (buffer) wl_buffer_destroy(buffer);
        if (pool) wl_shm_pool_destroy(pool);
        if (pixel_fd >= 0) close(pixel_fd);
        if (toplevel) xdg_toplevel_destroy(toplevel);
        if (xdg_surf) xdg_surface_destroy(xdg_surf);
        if (fractional_scale_obj) {
            wp_fractional_scale_v1_destroy(fractional_scale_obj);
        }
        if (fractional_scale_manager) {
            wp_fractional_scale_manager_v1_destroy(fractional_scale_manager);
        }
        // D5b: release the input objects before the display disconnects.
        if (pointer) wl_pointer_destroy(pointer);
        if (keyboard) wl_keyboard_destroy(keyboard);
        if (seat) wl_seat_destroy(seat);
        // D5d-2: release the text-input objects before the display disconnects.
        if (text_input) zwp_text_input_v3_destroy(text_input);
        if (text_input_manager) {
            zwp_text_input_manager_v3_destroy(text_input_manager);
        }
        if (surface) wl_surface_destroy(surface);
        if (output) wl_output_destroy(output);
        if (wm_base) xdg_wm_base_destroy(wm_base);
        if (shm) wl_shm_destroy(shm);
        if (compositor) wl_compositor_destroy(compositor);
        if (registry) wl_registry_destroy(registry);
        if (display) wl_display_disconnect(display);
    }
};

// ---------------------------------------------------------------------------
// Protocol callbacks. Free functions; `data` is always the Impl*.
// ---------------------------------------------------------------------------

// Recompute DPI from whatever we've measured so far. Called from the wl_output
// geometry and mode callbacks; safe to call before both have arrived.
static void recompute_dpi(WaylandWindowImpl* impl) {
    if (impl->phys_w_mm > 0 && impl->mode_w > 0) {
        const float inches = static_cast<float>(impl->phys_w_mm) / 25.4f;
        impl->dpi = static_cast<float>(impl->mode_w) / inches;
    }
}

static void output_geometry(void* data, wl_output*, int32_t, int32_t,
                            int32_t physical_width, int32_t physical_height,
                            int32_t, const char*, const char*, int32_t) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    impl->phys_w_mm = physical_width;
    impl->phys_h_mm = physical_height;
    recompute_dpi(impl);
}

static void output_mode(void* data, wl_output*, uint32_t, int32_t width,
                        int32_t height, int32_t refresh) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    impl->mode_w = width;
    impl->mode_h = height;
    // The end user's panel rate, in millihertz (240000 = 240Hz). Measured,
    // never hardcoded — refresh_rate() converts to Hz.
    impl->mode_refresh_millihz = refresh;
    recompute_dpi(impl);
}

static void output_done(void*, wl_output*) {}

// scale/name/description are newer wl_output events (v3/v4). We bind at v2, so
// a spec-compliant compositor should not send them — but KWin demonstrably
// ships `scale` anyway, and libwayland 1.26 ABORTS on any event whose listener
// slot is NULL (it warns, then aborts; it does NOT skip). The version cap is a
// promise we cannot enforce, not a guarantee — so every opcode gets a handler.
static void output_scale(void*, wl_output*, int32_t) {}

static void output_name(void*, wl_output*, const char*) {}

static void output_description(void*, wl_output*, const char*) {}

// wl_shm pushes a format event per supported pixel format. We hardcode
// ARGB8888, so this just acknowledges the event and keeps the listener
// non-NULL.
static void shm_format(void*, wl_shm*, uint32_t) {}

static void wm_base_ping(void* data, xdg_wm_base* wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static void xdg_surface_configure(void* data, xdg_surface* xdg_surface,
                                  uint32_t serial) {
    (void)data;
    xdg_surface_ack_configure(xdg_surface, serial);
}

// xdg_toplevel.configure delivers the surface size the compositor gave the
// window. D4m: this used to DISCARD it (unnamed params); now it is captured and
// reported by content_size(). A change here is a RESIZE event the App acts on.
// Note: the FIRST configure for a fresh toplevel is 0x0 (unsized); the real
// size arrives ASYNCHRONOUSLY after the first buffer commit (the compositor
// maps the window and reports it) — dispatch() roundtrips to catch it.
static void xdg_toplevel_configure(void* data, xdg_toplevel*, int32_t width,
                                   int32_t height, wl_array*) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    impl->configured_w = width;
    impl->configured_h = height;
    impl->configured = (width > 0 && height > 0);
}

// xdg_toplevel's remaining events. KWin sends configure_bounds (and may send
// wm_capabilities); a NULL listener slot aborts libwayland 1.26, so each gets
// a home. D5h-3: close now FIRES the registered close handler (the App wires it
// to request_close), so the title-bar/taskbar close button actually quits the
// app — it used to be a no-op ("for D4 there is nothing to quit").
static void xdg_toplevel_close(void* data, xdg_toplevel*) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    if (impl->close_handler) {
        impl->close_handler();
    }
}

static void xdg_toplevel_configure_bounds(void*, xdg_toplevel*, int32_t,
                                          int32_t) {}

static void xdg_toplevel_wm_capabilities(void*, xdg_toplevel*, wl_array*) {}

// wp_fractional_scale_v1's single event: the compositor's preferred fractional
// scale for this surface. Per the protocol, `scale` is the NUMERATOR of a
// fraction with denominator 120 (125% -> 150). We store the raw numerator and
// the computed float; fractional_scale() returns the float.
static void fractional_scale_preferred(void* data, wp_fractional_scale_v1*,
                                       uint32_t scale) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    impl->preferred_scale_raw = scale;
    impl->fractional_scale_val = static_cast<float>(scale) / 120.0f;
}

static const struct wp_fractional_scale_v1_listener kFractionalScaleListener = {
    fractional_scale_preferred,
};

// ---------------------------------------------------------------------------
// D5b: input listeners — wl_seat, wl_keyboard, wl_pointer. Every opcode gets a
// handler: libwayland 1.26 ABORTS the moment an event arrives whose listener
// slot is NULL, and KWin ships newer events than the bind version promises (the
// wl_output lesson). Most slots are no-ops for D5b — focus (D5c), scroll, IME
// (D5d) are later rungs — but the ones that matter feed the seam.
// ---------------------------------------------------------------------------

// wl_keyboard.keymap: a fd to the keymap. D5b only needs key CODES (not
// characters), so the keymap is unused — close the fd so it does not leak.
// D5d (IME/text) will mmap it to translate codes into characters.
static void keyboard_keymap(void*, wl_keyboard*, uint32_t, int32_t fd,
                            uint32_t) {
    if (fd >= 0) {
        close(fd);
    }
}

// wl_keyboard.enter/leave: keyboard focus arriving/leaving this surface. Focus
// tracking is D5c; for D5b these are no-ops that keep the slots non-NULL.
static void keyboard_enter(void*, wl_keyboard*, uint32_t, wl_surface*,
                           wl_array*) {}

static void keyboard_leave(void*, wl_keyboard*, uint32_t, wl_surface*) {}

// wl_keyboard.key: a key press or release. Feed the seam — KeyEvent{key,
// pressed}. `key` is the platform (evdev) key code, passed through as the
// backend-neutral int (a neutral mapping table is a cross-backend refinement for
// when a second backend lands). state: 1 = pressed, 0 = released.
static void keyboard_key(void* data, wl_keyboard*, uint32_t, uint32_t,
                         uint32_t key, uint32_t state) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    if (impl->key_handler) {
        impl->key_handler(KeyEvent{static_cast<int>(key),
                                   state == WL_KEYBOARD_KEY_STATE_PRESSED});
    }
}

// wl_keyboard.modifiers / repeat_info: modifier state and repeat rate. Not
// consumed for D5b (no modifier handling yet); no-ops that keep the slots
// non-NULL.
static void keyboard_modifiers(void*, wl_keyboard*, uint32_t, uint32_t,
                               uint32_t, uint32_t, uint32_t) {}

static void keyboard_repeat_info(void*, wl_keyboard*, int32_t, int32_t) {}

static const struct wl_keyboard_listener kKeyboardListener = {
    keyboard_keymap,     // keymap
    keyboard_enter,      // enter
    keyboard_leave,      // leave
    keyboard_key,        // key
    keyboard_modifiers,  // modifiers
    keyboard_repeat_info // repeat_info
};

// Map a Linux input button code to diesel's neutral button index (0 left,
// 1 right, 2 middle). Any other button passes through unchanged.
static int map_pointer_button(uint32_t button) {
    switch (button) {
        case 0x110:
            return 0; // BTN_LEFT
        case 0x111:
            return 1; // BTN_RIGHT
        case 0x112:
            return 2; // BTN_MIDDLE
        default:
            return static_cast<int>(button);
    }
}

// wl_pointer.enter/leave: pointer focus arriving/leaving this surface. Hover
// dispatch is a later refinement; enter ALSO carries a position, which we capture
// (a button could arrive before any motion event).
static void pointer_enter(void* data, wl_pointer*, uint32_t, wl_surface*,
                          wl_fixed_t x, wl_fixed_t y) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    impl->last_pointer_x = wl_fixed_to_double(x);
    impl->last_pointer_y = wl_fixed_to_double(y);
}

static void pointer_leave(void*, wl_pointer*, uint32_t, wl_surface*) {}

// wl_pointer.motion: the pointer moved. Track the position — a wl_pointer.button
// event carries NO position (the protocol: "the location of the click is given
// by the last motion"), so the button handler reads these.
static void pointer_motion(void* data, wl_pointer*, uint32_t, wl_fixed_t x,
                           wl_fixed_t y) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    impl->last_pointer_x = wl_fixed_to_double(x);
    impl->last_pointer_y = wl_fixed_to_double(y);
}

// wl_pointer.button: a button press or release at the last tracked position.
// Feed the seam — PointerEvent{last_x, last_y, button, pressed}.
static void pointer_button(void* data, wl_pointer*, uint32_t, uint32_t,
                           uint32_t button, uint32_t state) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    if (impl->pointer_handler) {
        impl->pointer_handler(PointerEvent{impl->last_pointer_x,
                                           impl->last_pointer_y,
                                           map_pointer_button(button),
                                           state ==
                                               WL_POINTER_BUTTON_STATE_PRESSED});
    }
}

// wl_pointer.axis and its companions: scroll events. Scroll dispatch is a later
// refinement (a test will demand it); no-ops that keep the slots non-NULL.
static void pointer_axis(void*, wl_pointer*, uint32_t, uint32_t, wl_fixed_t) {}

static void pointer_frame(void*, wl_pointer*) {}

static void pointer_axis_source(void*, wl_pointer*, uint32_t) {}

static void pointer_axis_stop(void*, wl_pointer*, uint32_t, uint32_t) {}

static void pointer_axis_discrete(void*, wl_pointer*, uint32_t, int32_t) {}

static void pointer_axis_value120(void*, wl_pointer*, uint32_t, int32_t) {}

static void pointer_axis_relative_direction(void*, wl_pointer*, uint32_t,
                                            uint32_t) {}

// wl_pointer.warp: the pointer moved without a device event (the surface moved,
// or confinement changed). Track the position like motion.
static void pointer_warp(void* data, wl_pointer*, wl_fixed_t x, wl_fixed_t y) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    impl->last_pointer_x = wl_fixed_to_double(x);
    impl->last_pointer_y = wl_fixed_to_double(y);
}

static const struct wl_pointer_listener kPointerListener = {
    pointer_enter,                   // enter
    pointer_leave,                   // leave
    pointer_motion,                  // motion
    pointer_button,                  // button
    pointer_axis,                    // axis
    pointer_frame,                   // frame
    pointer_axis_source,             // axis_source
    pointer_axis_stop,               // axis_stop
    pointer_axis_discrete,           // axis_discrete
    pointer_axis_value120,           // axis_value120
    pointer_axis_relative_direction, // axis_relative_direction
    pointer_warp                     // warp
};

// D5d-2: forward declaration — defined after the text-input listener (it
// attaches kTextInputListener), but seat_capabilities needs it when the seat
// arrives before the manager.
static void ensure_text_input(WaylandWindowImpl* impl);

// wl_seat.capabilities: which input devices this seat has. Create the
// keyboard/pointer ONLY when the seat offers the capability (protocol-correct),
// and attach their listeners in the same code path — so input_bound() being true
// guarantees the listeners are wired. Guarded so a later capabilities event (a
// seat regaining a capability) does not create a duplicate object.
static void seat_capabilities(void* data, wl_seat* seat, uint32_t capabilities) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && !impl->keyboard) {
        impl->keyboard = wl_seat_get_keyboard(seat);
        if (impl->keyboard) {
            wl_keyboard_add_listener(impl->keyboard, &kKeyboardListener, impl);
        }
    }
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && !impl->pointer) {
        impl->pointer = wl_seat_get_pointer(seat);
        if (impl->pointer) {
            wl_pointer_add_listener(impl->pointer, &kPointerListener, impl);
        }
    }
    // D5d-2: the seat is now bound — if the text-input manager already arrived
    // (registry order is compositor-chosen), pair them into a text-input object.
    ensure_text_input(impl);
}

// wl_seat.name: the seat's identifier. Not consumed for D5b (single-seat);
// no-op that keeps the slot non-NULL.
static void seat_name(void*, wl_seat*, const char*) {}

static const struct wl_seat_listener kSeatListener = {
    seat_capabilities, // capabilities
    seat_name          // name
};

// zwp_text_input_v3.enter: the seat's text-input focus arrived on this surface.
// Enable + commit — the protocol requires an enable on every focus change, and
// the request resets all prior state. We do NOT set_surrounding_text yet: the
// protocol says a client UNAWARE of the text around the cursor must not issue
// the request (signalling lack of support). D5d-3 routes composition to the
// focused component; the surrounding-text supply lands with the text-input
// component's cursor state (D5i) — a test will demand it there, not before.
static void text_input_enter(void* data, zwp_text_input_v3* text_input,
                             wl_surface* surface) {
    (void)data;
    (void)surface;
    zwp_text_input_v3_enable(text_input);
    zwp_text_input_v3_commit(text_input);
}

// zwp_text_input_v3.leave: focus left this surface. Disable + commit — the
// client should reset any preedit (the seam's router sees the empty state on
// the next event). The protocol says the compositor may ignore post-leave
// requests until the next enter; sending disable is still the correct,
// harmless response.
static void text_input_leave(void* data, zwp_text_input_v3* text_input,
                             wl_surface* surface) {
    (void)data;
    (void)surface;
    zwp_text_input_v3_disable(text_input);
    zwp_text_input_v3_commit(text_input);
}

// zwp_text_input_v3.preedit_string: the composition in progress changed (e.g.
// the pinyin being typed). `text` may be NULL (empty preedit — the composition
// was cleared). Delivered through the seam as a TextInputEvent with ONLY the
// preedit set; the committed field stays empty (the D5d-1 contract). Cursor
// begin/end are not consumed here — preedit rendering is a later refinement.
static void text_input_preedit_string(void* data, zwp_text_input_v3*,
                                      const char* text, int32_t, int32_t) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    if (impl->text_input_handler) {
        impl->text_input_handler(TextInputEvent{text ? text : "", ""});
    }
}

// zwp_text_input_v3.commit_string: text the IME finalized (e.g. the hanzi).
// `text` may be NULL (empty commit). Delivered through the seam as a
// TextInputEvent with ONLY the committed set — the router inserts it and
// clears the preedit.
static void text_input_commit_string(void* data, zwp_text_input_v3*,
                                     const char* text) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);
    if (impl->text_input_handler) {
        impl->text_input_handler(TextInputEvent{"", text ? text : ""});
    }
}

// zwp_text_input_v3.delete_surrounding_text: the IME asks to delete text
// around the cursor (backspace inside a composition). Not consumed for D5d-2
// (no focused text component yet); a no-op that keeps the slot non-NULL.
static void text_input_delete_surrounding_text(void*, zwp_text_input_v3*,
                                               uint32_t, uint32_t) {}

// zwp_text_input_v3.done: the double-buffered state (committed text, etc.)
// applies. Not consumed for D5d-2 — events are delivered as they arrive; the
// router (D5d-3) treats each event immediately. No-op, slot non-NULL.
static void text_input_done(void*, zwp_text_input_v3*, uint32_t) {}

// zwp_text_input_v3 v2 extras (action/language/preedit_hint): not consumed for
// D5d-2; no-ops that keep every slot non-NULL — KWin advertises the manager at
// v2, so these events may arrive.
static void text_input_action(void*, zwp_text_input_v3*, uint32_t, uint32_t) {}

static void text_input_language(void*, zwp_text_input_v3*, const char*) {}

static void text_input_preedit_hint(void*, zwp_text_input_v3*, uint32_t,
                                    uint32_t, uint32_t) {}

// All 9 slots non-NULL — the libwayland 1.26 abort law (a NULL slot kills the
// process the instant that event arrives).
static const struct zwp_text_input_v3_listener kTextInputListener = {
    text_input_enter,                  // enter
    text_input_leave,                  // leave
    text_input_preedit_string,         // preedit_string
    text_input_commit_string,          // commit_string
    text_input_delete_surrounding_text, // delete_surrounding_text
    text_input_done,                   // done
    text_input_action,                 // action (v2)
    text_input_language,               // language (v2)
    text_input_preedit_hint            // preedit_hint (v2)
};

// D5d-2: create the zwp_text_input_v3 object for the seat IF both the manager
// and the seat are bound and no text-input object exists yet. Called from BOTH
// the registry_global (manager-arrives-second) and seat_capabilities
// (seat-arrives-second) paths — the globals arrive in compositor-chosen order,
// so whichever lands second completes the pairing. Guarded against duplicates
// (a later capabilities event must not spawn a second object).
static void ensure_text_input(WaylandWindowImpl* impl) {
    if (impl->text_input || !impl->text_input_manager || !impl->seat) {
        return;
    }
    impl->text_input = zwp_text_input_manager_v3_get_text_input(
        impl->text_input_manager, impl->seat);
    if (impl->text_input) {
        // STATIC storage duration is mandatory (the listener is stored as a
        // pointer, no copy) — the same law as wl_output/wl_seat. EVERY slot of
        // the 9-event listener gets a handler: libwayland 1.26 aborts on a NULL
        // slot, and KWin advertises the manager at v2, so action/language/
        // preedit_hint events may arrive.
        zwp_text_input_v3_add_listener(impl->text_input, &kTextInputListener,
                                       impl);
    }
}

static void registry_global(void* data, wl_registry* registry, uint32_t name,
                            const char* interface, uint32_t version) {
    auto* impl = static_cast<WaylandWindowImpl*>(data);

    if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
        impl->compositor = static_cast<wl_compositor*>(
            wl_registry_bind(registry, name, &wl_compositor_interface,
                             version < 4 ? version : 4));
    } else if (std::strcmp(interface, wl_shm_interface.name) == 0) {
        impl->shm = static_cast<wl_shm*>(
            wl_registry_bind(registry, name, &wl_shm_interface,
                             version < 1 ? version : 1));
        if (impl->shm) {
            static const struct wl_shm_listener kShmListener = { shm_format };
            wl_shm_add_listener(impl->shm, &kShmListener, impl);
        }
    } else if (std::strcmp(interface, xdg_wm_base_interface.name) == 0) {
        impl->wm_base = static_cast<xdg_wm_base*>(
            wl_registry_bind(registry, name, &xdg_wm_base_interface,
                             version < 2 ? version : 2));
        if (impl->wm_base) {
            static const struct xdg_wm_base_listener kPingListener = {
                wm_base_ping,
            };
            xdg_wm_base_add_listener(impl->wm_base, &kPingListener, impl);
        }
    } else if (std::strcmp(interface, wl_output_interface.name) == 0) {
        // Bind at v2: geometry/mode/done are everything DPI measurement needs.
        impl->output = static_cast<wl_output*>(
            wl_registry_bind(registry, name, &wl_output_interface,
                             version < 2 ? version : 2));
        if (impl->output) {
            // STATIC storage duration is mandatory: wl_output_add_listener
            // stores the listener POINTER (wl_proxy_add_listener casts it to a
            // function-pointer array — no copy). A stack-local would dangle the
            // instant this callback returns, and every subsequent wl_output
            // event would dereference freed memory.
            //
            // EVERY slot must be non-NULL: libwayland 1.26 aborts the moment an
            // event arrives whose listener function is NULL. Even though we bind
            // at v2 (so scale/name/description "shouldn't" arrive), KWin may
            // still deliver them — so each event gets a handler.
            static struct wl_output_listener listener = {};
            listener.geometry = output_geometry;
            listener.mode = output_mode;
            listener.done = output_done;
            listener.scale = output_scale;
            listener.name = output_name;
            listener.description = output_description;
            wl_output_add_listener(impl->output, &listener, impl);
        }
    } else if (std::strcmp(interface,
                           wp_fractional_scale_manager_v1_interface.name) == 0) {
        // Optional: fractional scale info. Bound if the compositor offers it;
        // create() then requests a per-surface object from it. No listener —
        // the manager has requests only, no events.
        impl->fractional_scale_manager =
            static_cast<wp_fractional_scale_manager_v1*>(
                wl_registry_bind(registry, name,
                                 &wp_fractional_scale_manager_v1_interface,
                                 version < 1 ? version : 1));
    } else if (std::strcmp(interface, wl_seat_interface.name) == 0) {
        // D5b: bind the seat. Its capabilities event spawns wl_keyboard +
        // wl_pointer (seat_capabilities above). Bind at v1: capabilities is all
        // we need (name is cosmetic, single-seat).
        impl->seat = static_cast<wl_seat*>(
            wl_registry_bind(registry, name, &wl_seat_interface,
                             version < 1 ? version : 1));
        if (impl->seat) {
            // STATIC storage duration is mandatory (wl_seat_add_listener stores
            // the listener pointer, no copy) — the same law as wl_output.
            wl_seat_add_listener(impl->seat, &kSeatListener, impl);
        }
        // D5d-2: the seat is bound — if the text-input manager already arrived,
        // pair them now (whichever global lands second completes the pair).
        ensure_text_input(impl);
    } else if (std::strcmp(interface,
                           zwp_text_input_manager_v3_interface.name) == 0) {
        // D5d-2: the IME manager. Bind at v2 (KWin advertises v2; clamped to
        // whatever the compositor offers). The manager has no events — requests
        // only — so NO listener. The text-input object is created for the seat
        // (get_text_input takes a wl_seat, not a surface).
        impl->text_input_manager =
            static_cast<zwp_text_input_manager_v3*>(
                wl_registry_bind(registry, name,
                                 &zwp_text_input_manager_v3_interface,
                                 version < 2 ? version : 2));
        if (impl->text_input_manager) {
            ensure_text_input(impl);
        }
    }
}

static void registry_global_remove(void*, wl_registry*, uint32_t) {}

static const struct wl_registry_listener kRegistryListener = {
    registry_global,
    registry_global_remove,
};

// ---------------------------------------------------------------------------
// WaylandWindow
// ---------------------------------------------------------------------------

WaylandWindow::WaylandWindow() : impl_(new WaylandWindowImpl()) {}

WaylandWindow::~WaylandWindow() {
    delete impl_;
}

bool WaylandWindow::create(int, int) {
    WaylandWindowImpl* impl = impl_;

    impl->display = wl_display_connect(nullptr); // honors WAYLAND_DISPLAY
    if (!impl->display) {
        return false;
    }

    impl->registry = wl_display_get_registry(impl->display);
    wl_registry_add_listener(impl->registry, &kRegistryListener, impl);

    // Round-trip so the compositor pushes its globals; registry_global binds
    // compositor/shm/wm_base/output as they arrive. The output geometry/mode
    // events follow the bind and are drained by this round-trip, so DPI is
    // measured by the time create() returns.
    wl_display_roundtrip(impl->display);

    if (!impl->compositor || !impl->shm || !impl->wm_base) {
        // A required global is missing — not a usable compositor.
        return false;
    }

    // Build the xdg-toplevel surface chain.
    impl->surface = wl_compositor_create_surface(impl->compositor);

    // Fractional scale: add-on object for the surface so the compositor can
    // report its preferred (fractional) scale. Created before the commit +
    // roundtrip below so preferred_scale arrives during that drain. Optional —
    // only if the compositor offered the manager global.
    if (impl->fractional_scale_manager) {
        impl->fractional_scale_obj =
            wp_fractional_scale_manager_v1_get_fractional_scale(
                impl->fractional_scale_manager, impl->surface);
        if (impl->fractional_scale_obj) {
            wp_fractional_scale_v1_add_listener(impl->fractional_scale_obj,
                                                &kFractionalScaleListener,
                                                impl);
        }
    }

    impl->xdg_surf = xdg_wm_base_get_xdg_surface(impl->wm_base,
                                                    impl->surface);
    static const struct xdg_surface_listener kXdgSurfaceListener = {
        xdg_surface_configure,
    };
    xdg_surface_add_listener(impl->xdg_surf, &kXdgSurfaceListener, impl);

    impl->toplevel = xdg_surface_get_toplevel(impl->xdg_surf);
    static const struct xdg_toplevel_listener kXdgToplevelListener = {
        xdg_toplevel_configure,
        xdg_toplevel_close,
        xdg_toplevel_configure_bounds,
        xdg_toplevel_wm_capabilities,
    };
    xdg_toplevel_add_listener(impl->toplevel, &kXdgToplevelListener, impl);
    xdg_toplevel_set_title(impl->toplevel, "diesel");

    // An empty commit maps the surface and triggers the initial configure.
    wl_surface_commit(impl->surface);
    wl_display_roundtrip(impl->display);

    return true;
}

bool WaylandWindow::present(const uint8_t* pixels, int width, int height) {
    WaylandWindowImpl* impl = impl_;
    if (!impl->shm || !impl->surface || width <= 0 || height <= 0) {
        return false;
    }

    const int32_t stride = static_cast<int32_t>(width) * 4;
    const int32_t size = stride * static_cast<int32_t>(height);

    // Back the buffer with an anonymous memfd (the modern shm idiom; no
    // /dev/shm pathname to litter or race on).
    const int fd = memfd_create("diesel-pixels", MFD_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    if (ftruncate(fd, size) != 0) {
        close(fd);
        return false;
    }

    void* ptr = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (ptr == MAP_FAILED) {
        close(fd);
        return false;
    }
    std::memcpy(ptr, pixels, static_cast<size_t>(size));
    munmap(ptr, size);

    // Replace any previous buffer/pool/fd.
    if (impl->buffer) {
        wl_buffer_destroy(impl->buffer);
        impl->buffer = nullptr;
    }
    if (impl->pool) {
        wl_shm_pool_destroy(impl->pool);
        impl->pool = nullptr;
    }
    if (impl->pixel_fd >= 0) {
        close(impl->pixel_fd);
        impl->pixel_fd = -1;
    }

    impl->pixel_fd = fd;
    impl->pool = wl_shm_create_pool(impl->shm, fd, size);
    if (!impl->pool) {
        close(fd);
        impl->pixel_fd = -1;
        return false;
    }
    impl->buffer = wl_shm_pool_create_buffer(impl->pool, 0, width, height,
                                             stride, impl->format);
    if (!impl->buffer) {
        wl_shm_pool_destroy(impl->pool);
        impl->pool = nullptr;
        close(fd);
        impl->pixel_fd = -1;
        return false;
    }

    wl_surface_attach(impl->surface, impl->buffer, 0, 0);
    wl_surface_damage_buffer(impl->surface, 0, 0, width, height);
    wl_surface_commit(impl->surface);

    return true;
}

void WaylandWindow::dispatch() {
    WaylandWindowImpl* impl = impl_;
    if (!impl->display) {
        return;
    }
    // Drain pending events, flushing so the compositor can respond. A bounded
    // number of rounds covers the configure + output events without blocking
    // forever on a compositor that has nothing more to say.
    for (int round = 0; round < 32; ++round) {
        wl_display_flush(impl->display);
        const int n = wl_display_dispatch_pending(impl->display);
        if (n < 0) {
            break; // connection error
        }
    }
    // D4m: some compositor events arrive ASYNCHRONOUSLY after a request — most
    // notably the xdg_toplevel size configure that follows a buffer commit (the
    // compositor maps the window, then reports its size). dispatch_pending is
    // non-blocking and returns before those arrive, so the configured size
    // would be missed. A blocking roundtrip waits for the compositor to process
    // everything we've sent and respond, so the configure is captured.
    wl_display_roundtrip(impl->display);
}

float WaylandWindow::dpi() const {
    return impl_->dpi;
}

uint32_t WaylandWindow::buffer_format() const {
    return impl_->format;
}

float WaylandWindow::fractional_scale() const {
    return impl_->fractional_scale_val;
}

float WaylandWindow::refresh_rate() const {
    // Millihertz -> Hz. 0 when the compositor never sent a mode event.
    return static_cast<float>(impl_->mode_refresh_millihz) / 1000.0f;
}

bool WaylandWindow::content_size(int& width, int& height) const {
    // The size from xdg_toplevel.configure. False until a positive-size
    // configure has arrived (no configure yet, or the compositor reported 0x0).
    if (!impl_->configured) {
        width = 0;
        height = 0;
        return false;
    }
    width = impl_->configured_w;
    height = impl_->configured_h;
    return true;
}

// D4o: the idle-wake, Wayland-idiomatic. poll(2) on the wl_display fd is a
// KERNEL-BLOCKING wait — the thread sleeps and the kernel INTERRUPTS it the
// instant the compositor drops events on the fd. This is not polling in the
// busy-wait sense; it is the interrupt the Commander asked for. Returns true if
// the fd became readable (events pending) within timeout_ms. Does NOT dispatch —
// the App drains via dispatch() so the event-wait and the event-processing stay
// separate (the seam reports, the App decides).
bool WaylandWindow::wait_for_event(int timeout_ms) {
    if (!impl_->display) {
        return false; // no connection — nothing to wait on
    }
    const int fd = wl_display_get_fd(impl_->display);
    if (fd < 0) {
        return false;
    }
    struct pollfd pfd = {fd, POLLIN, 0};
    const int ret = ::poll(&pfd, 1, timeout_ms);
    if (ret <= 0) {
        return false; // timeout or error — no event
    }
    // Readable means events pending. POLLERR/POLLHUP are not events (the
    // connection broke); only POLLIN counts as a deliverable wake.
    return (pfd.revents & POLLIN) != 0;
}

// D5b: store the key handler in the Impl. The wl_keyboard listener (keyboard_key)
// invokes it when a real key event arrives from the compositor.
void WaylandWindow::set_key_handler(std::function<void(const KeyEvent&)> handler) {
    impl_->key_handler = std::move(handler);
}

// D5h-3: store the close-request handler in the Impl. The xdg_toplevel.close
// listener (xdg_toplevel_close) invokes it when the compositor asks to close.
void WaylandWindow::set_close_handler(std::function<void()> handler) {
    impl_->close_handler = std::move(handler);
}

// D5b: store the pointer handler in the Impl. The wl_pointer listener
// (pointer_button) invokes it when a real button event arrives.
void WaylandWindow::set_pointer_handler(
        std::function<void(const PointerEvent&)> handler) {
    impl_->pointer_handler = std::move(handler);
}

// D5b: true once wl_seat is bound AND both wl_keyboard and wl_pointer were
// created (seat_capabilities attaches their listeners in the same code path, so
// "bound" guarantees "listening").
bool WaylandWindow::input_bound() const {
    return impl_->keyboard != nullptr && impl_->pointer != nullptr;
}

// D5d-2: store the text-input handler in the Impl. The zwp_text_input_v3
// listeners (text_input_preedit_string / text_input_commit_string) invoke it
// when a real composition event arrives from the compositor.
void WaylandWindow::set_text_input_handler(
        std::function<void(const TextInputEvent&)> handler) {
    impl_->text_input_handler = std::move(handler);
}

// D5d-2: true once zwp_text_input_manager_v3 is bound AND a zwp_text_input_v3
// object was created for the seat (ensure_text_input attaches the 9-slot
// listener in the same code path, so "bound" guarantees "listening").
bool WaylandWindow::text_input_bound() const {
    return impl_->text_input != nullptr;
}

// D5d-2: true once zwp_text_input_manager_v3 is bound — the compositor
// OFFERS the IME protocol. Distinct from text_input_bound(): a compositor that
// lacks the manager can never bind a text-input object, and the structural
// test skips honestly there (the protocol is optional).
bool WaylandWindow::text_input_supported() const {
    return impl_->text_input_manager != nullptr;
}

} // namespace diesel