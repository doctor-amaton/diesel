// M1: the hand-rolled macOS window — diesel's second real display, and the
// proof the Window seam was never Wayland's secret. Hand-rolled Cocoa, no
// wrapper library: NSApplication bootstrapped by hand, a TRANSPARENT NSWindow
// (the Chief's ruling: true transparency is non-negotiable), present() wrapping
// the offscreen ARGB8888 premul buffer in a CGImage on the content view's
// layer, and the Cocoa run loop (CFRunLoopRunInMode) as the interrupt-driven
// event wait — the wayland_window poll(2) precedent, in macOS dialect.
//
// Every measured value stays measured: the device pixel ratio is the window's
// backing scale factor, the content size is the view's own bounds, the refresh
// rate is the display mode of the screen the window sits on. Nothing is
// hardcoded to this box's panel — the same law as the Wayland window.
//
// Threading law: the App's frame loop runs on the thread that called run() —
// main(), where Cocoa lives. present()/dispatch()/wait_for_event() touch
// AppKit and require that same thread. This is the App's contract, inherited,
// not invented here.

#include <diesel/macos_window.hpp>

#include <AppKit/AppKit.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreFoundation/CoreFoundation.h>

#include <cstdint>
#include <functional>

// The impl type the ObjC classes below hold — forward-declared at global
// scope so the @interfaces can name it; the full definition rides the
// namespace below (the ObjC declarations themselves live at GLOBAL scope —
// the language's law, not a preference).
namespace diesel {
struct MacOSWindowImpl;
}

// ---------------------------------------------------------------------------
// DieselView — the layer-backed content view. It is the window's event face:
// keys, pointer, and motion all land here and are fed into the seam's
// handlers. Window-space y is FLIPPED to the top-left origin (Cocoa's view
// coordinates are bottom-left; the seam's hit-testing expects top-left — the
// Wayland surface-local convention).
// ---------------------------------------------------------------------------
@interface DieselView : NSView {
 @package
    diesel::MacOSWindowImpl* impl;
}
@end

// ---------------------------------------------------------------------------
// DieselWindowDelegate — the close seam. windowShouldClose fires on the
// title-bar close button (and any other compositor-side close); the handler
// stops the App's frame loop, and YES lets the window close. The window
// OBJECT survives (the impl owns it, +1) — only its on-screen life ends.
// ---------------------------------------------------------------------------
@interface DieselWindowDelegate : NSObject<NSWindowDelegate> {
 @package
    diesel::MacOSWindowImpl* impl;
}
@end

namespace diesel {

// The implementation behind the pimpl — handlers, the window/view/delegate
// pointers, the color space, and the measured values. The ObjC classes above
// hold a raw pointer to this (they are the window's own children; their lives
// are bounded by the window's, which is bounded by this).
struct MacOSWindowImpl {
    std::function<void(const KeyEvent&)> key_handler;
    std::function<void(const PointerEvent&)> pointer_handler;
    std::function<void(float, float)> motion_handler;
    std::function<void()> close_handler;

    bool created = false;
    int logical_w = 0;
    int logical_h = 0;
    float scale = 1.0f;      // backing scale factor, measured at create
    float refresh_hz = 0.0f; // the screen's mode rate, measured at create

    NSWindow* window = nullptr;   // owned (+1, released in the dtor)
    DieselView* view = nullptr;   // owned by the window (contentView)
    DieselWindowDelegate* delegate = nullptr; // owned (+1 — delegate is weak)
    CGColorSpaceRef color_space = nullptr;    // owned (+1, released in dtor)
};

// ---------------------------------------------------------------------------
// THE KEY MAPPING — NSEvent's hardware keyCode to the evdev code the Wayland
// window passes through as the backend-neutral KeyEvent.key: one neutral
// namespace, two backends. The kVK_ side is PROBED against the SDK's own
// HIToolbox/Events.h (verified 2026-12-30, not remembered); the evdev side is
// linux/input-event-codes.h — the stable kernel ABI, the same codes the
// Wayland window relays from the kernel. 0 = unmapped: the key is DROPPED, an
// honest "not known yet", never a wrong code in the seam's namespace.
// ---------------------------------------------------------------------------
static const int kEvdevForKeyCode[128] = {
    // letters (US layout)
    /* 0x00 */ 30,  /* 0x01 */ 31,  /* 0x02 */ 32,  /* 0x03 */ 33,
    /* 0x04 */ 35,  /* 0x05 */ 34,  /* 0x06 */ 44,  /* 0x07 */ 45,
    /* 0x08 */ 46,  /* 0x09 */ 47,  /* 0x0A */ 0,
    /* 0x0B */ 48,  /* 0x0C */ 16,  /* 0x0D */ 17,  /* 0x0E */ 18,
    /* 0x0F */ 19,  /* 0x10 */ 21,  /* 0x11 */ 20,
    // digit row
    /* 0x12 */ 2,   /* 0x13 */ 3,   /* 0x14 */ 4,   /* 0x15 */ 5,
    /* 0x16 */ 7,   /* 0x17 */ 6,
    /* 0x18 */ 13,  // =  -> KEY_EQUAL
    /* 0x19 */ 10,  /* 0x1A */ 8,
    /* 0x1B */ 12,  // -  -> KEY_MINUS
    /* 0x1C */ 9,   /* 0x1D */ 11,
    /* 0x1E */ 27,  // ]  -> KEY_RIGHTBRACE
    /* 0x1F */ 24,  /* 0x20 */ 22,
    /* 0x21 */ 26,  // [  -> KEY_LEFTBRACE
    /* 0x22 */ 23,  /* 0x23 */ 25,
    /* 0x24 */ 28,  // Return -> KEY_ENTER
    /* 0x25 */ 38,  /* 0x26 */ 36,
    /* 0x27 */ 40,  // '  -> KEY_APOSTROPHE
    /* 0x28 */ 37,
    /* 0x29 */ 39,  // ;  -> KEY_SEMICOLON
    /* 0x2A */ 43,  // \  -> KEY_BACKSLASH
    /* 0x2B */ 51,  // ,  -> KEY_COMMA
    /* 0x2C */ 53,  // /  -> KEY_SLASH
    /* 0x2D */ 49,  /* 0x2E */ 50,
    /* 0x2F */ 52,  // .  -> KEY_DOT
    /* 0x30 */ 15,  // Tab -> KEY_TAB
    /* 0x31 */ 57,  // Space -> KEY_SPACE
    /* 0x32 */ 41,  // ` -> KEY_GRAVE
    /* 0x33 */ 14,  // Delete -> KEY_BACKSPACE
    /* 0x34 */ 0,
    /* 0x35 */ 1,   // Escape -> KEY_ESC
    /* 0x36 */ 126, // RightCommand -> KEY_RIGHTMETA
    /* 0x37 */ 125, // Command -> KEY_LEFTMETA
    /* 0x38 */ 42,  // Shift -> KEY_LEFTSHIFT
    /* 0x39 */ 58,  // CapsLock -> KEY_CAPSLOCK
    /* 0x3A */ 56,  // Option -> KEY_LEFTALT
    /* 0x3B */ 29,  // Control -> KEY_LEFTCTRL
    /* 0x3C */ 54,  // RightShift -> KEY_RIGHTSHIFT
    /* 0x3D */ 100, // RightOption -> KEY_RIGHTALT
    /* 0x3E */ 97,  // RightControl -> KEY_RIGHTCTRL
    /* 0x3F */ 0,   // Function — no evdev equivalent; dropped
    // 0x40..0x7A: function keys, keypad, media — NOT mapped. The evdev
    // keypad values are not trusted to memory here (probed-never-guessed:
    // a wrong code in the seam's namespace is worse than a drop); the table
    // grows with a failing test's demand, never speculatively.
    // arrows (0x7B..0x7E -> LEFT/RIGHT/DOWN/UP)
    /* 0x7B */ 105, /* 0x7C */ 106, /* 0x7D */ 108, /* 0x7E */ 103,
};

static_assert(sizeof(kEvdevForKeyCode) / sizeof(kEvdevForKeyCode[0]) == 128,
              "the key table must span every NSEvent keyCode (0..127)");

// ---------------------------------------------------------------------------
// THE NSAPPLICATION BOOTSTRAP — once per process, on the main thread. Regular
// activation policy: a real app (Dock presence), not a background agent.
// finishLaunching processes the deferred launch queue; activation brings the
// window forward so it takes key focus.
// ---------------------------------------------------------------------------
static void bootstrap_nsapp() {
    static bool done = false;
    if (done) return;
    done = true;
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp finishLaunching];
    [NSApp activateIgnoringOtherApps:YES];
}

// ---------------------------------------------------------------------------
// MacOSWindow — the seam implementation.
// ---------------------------------------------------------------------------

MacOSWindow::MacOSWindow() : impl_(new MacOSWindowImpl()) {}

MacOSWindow::~MacOSWindow() {
    MacOSWindowImpl* impl = impl_;
    if (impl->window) {
        [impl->window close];     // end its on-screen life (idempotent)
        [impl->window release];   // the +1 from alloc/init
        impl->window = nullptr;
    }
    if (impl->delegate) {
        [impl->delegate release]; // the delegate is WEAK on the window — we own it
        impl->delegate = nullptr;
    }
    if (impl->color_space) {
        CGColorSpaceRelease(impl->color_space);
        impl->color_space = nullptr;
    }
    // The view dies with the window (contentView is retained by it); impl_
    // holds no pointer past this point.
    delete impl;
}

bool MacOSWindow::create(int width, int height) {
    MacOSWindowImpl* impl = impl_;
    if (impl->created) {
        return true; // idempotent — the window is already live
    }

    // The machine's own word on displays: zero active displays means no
    // window server to talk to (truly headless) — an honest false, the
    // Wayland create()'s "no compositor" precedent.
    uint32_t display_count = 0;
    CGGetActiveDisplayList(0, nullptr, &display_count);
    if (display_count == 0) {
        return false;
    }

    bootstrap_nsapp();

    const NSRect frame = NSMakeRect(0, 0, width, height);
    impl->window = [[NSWindow alloc]
        initWithContentRect:frame
                  styleMask:NSWindowStyleMaskTitled |
                            NSWindowStyleMaskClosable |
                            NSWindowStyleMaskMiniaturizable |
                            NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    if (!impl->window) {
        return false;
    }
    [impl->window setTitle:@"diesel"];

    // TRUE TRANSPARENCY — the Chief's ruling. The content area is fully
    // transparent; the system draws the title bar (the WM-decoration
    // equivalent of the Wayland toplevel).
    [impl->window setOpaque:NO];
    [impl->window setBackgroundColor:[NSColor clearColor]];
    [impl->window setHasShadow:YES];

    // The content view: layer-backed, so present() hands the layer a CGImage.
    DieselView* view = [[DieselView alloc] initWithFrame:frame];
    view->impl = impl;
    [view setWantsLayer:YES];
    [impl->window setContentView:view];
    [view release]; // the window owns the content view from here on
    impl->view = view;

    // The delegate is WEAK on the window — the impl holds the only +1.
    DieselWindowDelegate* delegate = [[DieselWindowDelegate alloc] init];
    delegate->impl = impl;
    [impl->window setDelegate:delegate];
    impl->delegate = delegate;

    [impl->window makeFirstResponder:view];
    [impl->window center];
    [impl->window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];

    // MEASURED, never hardcoded: the backing scale (the device pixel ratio)
    // and the screen's mode rate (the refresh rate of the output THIS window
    // sits on — its own screen, not "the main display" by assumption).
    impl->scale = static_cast<float>([impl->window backingScaleFactor]);
    impl->refresh_hz = 0.0f;
    {
        NSScreen* screen = [impl->window screen] ?: [NSScreen mainScreen];
        CGDirectDisplayID display = CGMainDisplayID();
        NSNumber* number =
            [screen.deviceDescription objectForKey:@"NSScreenNumber"];
        if (number) {
            display =
                static_cast<CGDirectDisplayID>([number unsignedIntegerValue]);
        }
        CGDisplayModeRef mode = CGDisplayCopyDisplayMode(display);
        if (mode) {
            impl->refresh_hz =
                static_cast<float>(CGDisplayModeGetRefreshRate(mode));
            CFRelease(mode);
        }
    }

    // The color space for present()'s CGImages — DeviceRGB, created once.
    // (The Wayland path carries no color space either; the compositor treats
    // ARGB8888 as sRGB by convention. DeviceRGB is macOS's unmanaged space —
    // the visually equivalent choice for UI content.)
    impl->color_space = CGColorSpaceCreateDeviceRGB();
    if (!impl->color_space) {
        [impl->window close];
        [impl->window release];
        impl->window = nullptr;
        return false;
    }

    impl->logical_w = width;
    impl->logical_h = height;
    impl->created = true;
    return true;
}

bool MacOSWindow::present(const uint8_t* pixels, int width, int height) {
    MacOSWindowImpl* impl = impl_;
    if (!impl->created || !pixels || width <= 0 || height <= 0) {
        return false;
    }
    const size_t len =
        static_cast<size_t>(width) * static_cast<size_t>(height) * 4;

    // Copy ONCE — the layer draws asynchronously, so the caller's buffer dies
    // with the call (the CFData owns the copy; the provider retains it).
    CFDataRef data = CFDataCreate(kCFAllocatorDefault, pixels, len);
    if (!data) {
        return false;
    }
    CGDataProviderRef provider = CGDataProviderCreateWithCFData(data);
    CFRelease(data);
    if (!provider) {
        return false;
    }

    // ARGB8888 premul (Skia N32 on little-endian: bytes B,G,R,A per word
    // 0xAARRGGBB) is the EXACT match for kCGBitmapByteOrder32Little |
    // kCGImageAlphaPremultipliedFirst — zero conversion, measured against
    // the byte order, not hoped for. The casts compose the two enum halves
    // into CGBitmapInfo without the deprecated cross-enum bitwise op.
    const CGBitmapInfo bitmap_info =
        static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Little) |
        static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedFirst);
    CGImageRef image = CGImageCreate(
        static_cast<size_t>(width), static_cast<size_t>(height), 8, 32,
        static_cast<size_t>(width) * 4, impl->color_space, bitmap_info,
        provider, nullptr, false, kCGRenderingIntentDefault);
    CFRelease(provider);
    if (!image) {
        return false;
    }

    // The layer's contentsScale follows the window's CURRENT backing scale —
    // re-read per frame, so a window moved between differently-scaled
    // displays renders 1:1 on both (the pixel_ratio law, kept honest).
    DieselView* view = impl->view;
    view.layer.contentsScale =
        static_cast<float>(view.window.backingScaleFactor);
    view.layer.contents = (__bridge id)image; // the layer retains the image
    CGImageRelease(image); // balance our +1 from CGImageCreate
    return true;
}

void MacOSWindow::dispatch() {
    MacOSWindowImpl* impl = impl_;
    if (!impl->created) {
        return;
    }
    @autoreleasepool {
        // A single non-blocking pass: every Cocoa source ready RIGHT NOW is
        // processed (resize, input, close), then control returns. The bounded
        // drain, the wayland_window dispatch_pending precedent — the seam
        // reports, the App decides.
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0, false);
    }
}

float MacOSWindow::refresh_rate() const {
    return impl_->refresh_hz; // measured at create from the window's screen
}

bool MacOSWindow::content_size(int& width, int& height) const {
    MacOSWindowImpl* impl = impl_;
    if (!impl->created || !impl->view) {
        width = 0;
        height = 0;
        return false;
    }
    // The view's own bounds — the LIVE logical geometry. A user resize
    // updates it with the window; the App re-reads it every frame (the
    // rendering-authority law). Points, not pixels: pixel_ratio() carries
    // the scale to physical.
    const NSRect bounds = [impl->view bounds];
    width = static_cast<int>(bounds.size.width);
    height = static_cast<int>(bounds.size.height);
    return true;
}

float MacOSWindow::pixel_ratio() const {
    // MEASURED from the window server — 2.0 on Retina, 1.0 elsewhere. The
    // App multiplies the logical content size by this to render at PHYSICAL
    // resolution (the blurry-text fix, the pixel_ratio() law).
    return impl_->scale;
}

bool MacOSWindow::wait_for_event(int timeout_ms) {
    MacOSWindowImpl* impl = impl_;
    if (!impl->created) {
        return false; // no window — nothing to wait on
    }
    bool handled = false;
    @autoreleasepool {
        // CFRunLoopRunInMode BLOCKS the thread and wakes it the instant Cocoa
        // drops an event — the interrupt-driven wait, the wayland_window
        // poll(2) precedent in macOS dialect. returnAfterSourceHandled: the
        // seam reports ONE handled event; the App drains the rest via
        // dispatch() (the separation the seam's contract keeps). timeout <= 0
        // is the non-blocking pass (the App's idle drain, timeout 0).
        const CFRunLoopRunResult result = CFRunLoopRunInMode(
            kCFRunLoopDefaultMode,
            timeout_ms > 0 ? timeout_ms / 1000.0 : 0.0, true);
        handled = (result == kCFRunLoopRunHandledSource);
    }
    return handled;
}

void MacOSWindow::set_key_handler(
    std::function<void(const KeyEvent&)> handler) {
    impl_->key_handler = std::move(handler);
}

void MacOSWindow::set_pointer_handler(
    std::function<void(const PointerEvent&)> handler) {
    impl_->pointer_handler = std::move(handler);
}

void MacOSWindow::set_motion_handler(
    std::function<void(float, float)> handler) {
    impl_->motion_handler = std::move(handler);
}

void MacOSWindow::set_close_handler(std::function<void()> handler) {
    impl_->close_handler = std::move(handler);
}

} // namespace diesel

// ---------------------------------------------------------------------------
// The ObjC implementations — GLOBAL scope (the language's law), riding the
// namespace's types. The view's methods feed the seam's handlers; the y
// flip to the seam's top-left window space happens here, once, at the edge.
// ---------------------------------------------------------------------------
@implementation DieselView

- (BOOL)acceptsFirstResponder {
    return YES; // the view takes keys once the window makes it first responder
}

- (void)keyDown:(NSEvent*)event {
    if (!impl || !impl->key_handler) return;
    const int code =
        event.keyCode < 128 ? diesel::kEvdevForKeyCode[event.keyCode] : 0;
    if (code == 0) return; // unmapped — dropped, never a wrong code
    impl->key_handler(diesel::KeyEvent{code, true});
}

- (void)keyUp:(NSEvent*)event {
    if (!impl || !impl->key_handler) return;
    const int code =
        event.keyCode < 128 ? diesel::kEvdevForKeyCode[event.keyCode] : 0;
    if (code == 0) return;
    impl->key_handler(diesel::KeyEvent{code, false});
}

// The window-space position of an event, y flipped to the seam's convention.
- (void)feedPointer:(NSEvent*)event pressed:(BOOL)pressed {
    if (!impl || !impl->pointer_handler) return;
    const NSPoint p = [self convertPoint:[event locationInWindow] fromView:nil];
    const float x = static_cast<float>(p.x);
    const float y = static_cast<float>(self.bounds.size.height - p.y);
    impl->pointer_handler(
        diesel::PointerEvent{x, y, static_cast<int>(event.buttonNumber),
                             pressed});
}

- (void)mouseDown:(NSEvent*)event {
    [self feedPointer:event pressed:YES];
}

- (void)mouseUp:(NSEvent*)event {
    [self feedPointer:event pressed:NO];
}

- (void)feedMotion:(NSEvent*)event {
    if (!impl || !impl->motion_handler) return;
    const NSPoint p = [self convertPoint:[event locationInWindow] fromView:nil];
    const float x = static_cast<float>(p.x);
    const float y = static_cast<float>(self.bounds.size.height - p.y);
    impl->motion_handler(x, y);
}

- (void)mouseMoved:(NSEvent*)event {
    [self feedMotion:event];
}

// A drag IS motion — the glass follows the cursor through the press too.
- (void)mouseDragged:(NSEvent*)event {
    [self feedMotion:event];
}

// The tracking area is what makes mouseMoved: arrive at all (NSView does not
// receive it without one). Rebuilt whenever the view's geometry changes.
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea* area in [self.trackingAreas copy]) {
        [self removeTrackingArea:area];
    }
    NSTrackingArea* area = [[NSTrackingArea alloc]
        initWithRect:[self bounds]
             options:NSTrackingMouseMoved | NSTrackingActiveAlways |
                         NSTrackingInVisibleRect
               owner:self
            userInfo:nil];
    [self addTrackingArea:area];
    [area release]; // the view retains what it adds
}

@end

@implementation DieselWindowDelegate

- (BOOL)windowShouldClose:(NSWindow*)window {
    if (impl && impl->close_handler) {
        impl->close_handler();
    }
    return YES; // let it close — the App's loop ends via request_close()
}

@end