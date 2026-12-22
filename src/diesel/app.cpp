#include <diesel/app.hpp>

#include <diesel/component.hpp>
#include <diesel/rect.hpp>
#include <diesel/window.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

namespace diesel {
namespace {

// D4k: walk the tree; the HIGHEST feature tier any component demands. A
// transform demands kTransform; a runtime shader effect (a source string the
// backend interprets at draw time) demands kRuntimeShader — the ceiling. Plain
// fills demand nothing above kFlatFill.
FeatureLevel required_level(const Component& component) {
    FeatureLevel level = FeatureLevel::kFlatFill;
    if (!component.transform().is_identity()) {
        level = FeatureLevel::kTransform;
    }
    if (!component.effect().empty()) {
        level = FeatureLevel::kRuntimeShader;
    }
    for (const auto& child : component.children()) {
        level = std::max(level, required_level(*child));
    }
    return level;
}

// D4h: walk the tree; true if ANY component is dirty (needs a re-render) or
// animating (a shader effect wants continuous frames). This is the loop's work
// predicate — render when true, idle gracefully when false.
bool any_work(const Component& component) {
    if (component.is_dirty() || component.is_animating()) {
        return true;
    }
    for (const auto& child : component.children()) {
        if (any_work(*child)) {
            return true;
        }
    }
    return false;
}

// D4h: the render path's after-paint clear — wipe dirty on every component once
// the tree has been rendered. Without this a rendered tree would stay dirty and
// the loop would repaint it every frame (no graceful idle).
void clear_dirty_tree(Component& component) {
    component.clear_dirty();
    for (const auto& child : component.children()) {
        clear_dirty_tree(*child);
    }
}

// D5j-1: advance the animation timelines on this frame's shader clock — the
// AnimationRegistry seam's FIRST user. A finite animation (the press-spring)
// needs a per-frame tick to progress; the work predicate (any_work) already
// keeps the loop rendering while a component is animating, so ticking here is
// the other half: the spring advances on real time and COMPLETES (its
// advance_spring clears animating when done, so the tree can idle again — the
// graceful-idle law holds for a finished animation). This is the v0 of the
// registry (a tree walk consulting the per-component boolean seam); a
// standalone registry vector lands when concurrent multi-rate animations
// demand it (TDD law — ARCHITECTURE.md: no speculative animation engine).
void tick_animations(Component& component, float time) {
    if (component.is_springing()) {
        component.advance_spring(time);
    }
    for (const auto& child : component.children()) {
        tick_animations(*child, time);
    }
}

// D4l: the damage region = the union of the DIRTY / ANIMATING components'
// rects. This is the only region the backend redraws; everything else is
// RETAINED on the persistent surface. D4p-1: the region uses each layer's
// TRANSFORMED extent (painted_bounds), not its layout bounds — a rotated layer
// paints past its layout bounds, and the damage region must cover what it
// actually paints (the D4l known limitation, now closed).
//
// D4p-2: (ox, oy) is the WINDOW-space origin of this component's PARENT (the
// accumulated ancestor offset), exactly as in the compositor walk. painted_bounds
// is PARENT-relative, so it is translated into WINDOW space here — the damage
// region the App hands the backend MUST live in the same space the compositor
// paints in, or the damage-skip and the begin_damage clear/clip would target the
// wrong pixels for any nested layer.
Rect compute_damage(const Component& component, float ox, float oy) {
    Rect damage; // empty
    if (component.is_dirty() || component.is_animating()) {
        damage = component.painted_bounds().translated_by(ox, oy);
    }
    for (const auto& child : component.children()) {
        damage = damage.united_with(
            compute_damage(*child, ox + component.x(), oy + component.y()));
    }
    return damage;
}

// D5b-4: pointer hit-testing. Find the DEEPEST component whose WINDOW-space box
// contains the pointer, and invoke its set_on_pointer handler. (ox, oy) is the
// window-space origin of this component's PARENT — the exact accumulation
// compute_damage uses (D4p-2), so a hit lands on the same pixels the compositor
// paints. Children paint on top (later document order), so they are checked
// first, in REVERSE; the first geometric hit wins and the walk stops (the event
// does NOT bubble to ancestors — a refinement for a later rung). A hit component
// with no handler simply consumes the event silently.
bool dispatch_pointer_tree(const Component& component, const PointerEvent& event,
                           float ox, float oy) {
    const float cx = ox + component.x(); // this component's window-space left
    const float cy = oy + component.y(); // this component's window-space top
    const auto& children = component.children();
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        if (dispatch_pointer_tree(**it, event, cx, cy)) {
            return true; // a descendant was hit
        }
    }
    if (event.x >= cx && event.x < cx + component.width() &&
        event.y >= cy && event.y < cy + component.height()) {
        if (component.pointer_handler()) {
            component.pointer_handler()(event);
        }
        return true; // this component is the hit
    }
    return false;
}

// D5c-2: collect the FOCUSABLE components of the tree in DOCUMENT order (pre-order
// DFS: a component, then its children). focus_next/focus_previous walk this list;
// document order is the tab order until an explicit tab_index refinement demands
// otherwise.
void collect_focusables(const std::shared_ptr<Component>& component,
                        std::vector<std::shared_ptr<Component>>& out) {
    if (!component) {
        return;
    }
    if (component->is_focusable()) {
        out.push_back(component);
    }
    for (const auto& child : component->children()) {
        collect_focusables(child, out);
    }
}

} // namespace

bool App::has_work() const { return root_ && any_work(*root_); }

// D4k: what the mounted tree demands of a backend. See required_feature_level.
FeatureLevel App::required_feature_level() const {
    if (!root_) {
        return FeatureLevel::kFlatFill;
    }
    return required_level(*root_);
}

// D4: the frame-pacing target. Reads the END USER's probed refresh through the
// window seam and applies the user's cap — never hardcoded to this box's panel.
float App::target_frame_rate() const {
    // Conservative default when the refresh can't be probed (headless / fake
    // window). Real runs probe the actual panel rate via the window.
    static constexpr float kDefaultFrameRateHz = 60.0f;

    const float refresh = window_ ? window_->refresh_rate() : 0.0f;
    float target = refresh;
    // A cap (if set) pulls the target down; we never exceed the panel.
    if (max_frame_rate_hz_ > 0.0f &&
        (target <= 0.0f || max_frame_rate_hz_ < target)) {
        target = max_frame_rate_hz_;
    }
    if (target <= 0.0f) {
        target = kDefaultFrameRateHz;
    }
    return target;
}

// D4h-2: signal that work is available (a reactive prop change marked something
// dirty). Set the predicate and notify the idle loop so it wakes AT ONCE rather
// than waiting for the next idle-timeout poll. Called from the wake hook that
// Component::notify fires, which may be on any thread — hence the mutex.
void App::signal_work() {
    {
        std::lock_guard<std::mutex> lock(work_mutex_);
        work_pending_ = true;
    }
    work_cv_.notify_one();
}

// D4h-2: block the idle loop until work is signaled or the idle timeout
// expires. The timeout keeps a bounded run from hanging on a clean tree (the
// loop re-checks has_work() and eventually max_frames_ is reached); reactive
// changes bypass the wait entirely via signal_work(). This is the graceful
// idle made event-driven: wait for an event, don't spin, don't repaint.
void App::wait_for_work() {
    // Idle safety-net timeout = one frame interval at the current pacing
    // target (derived, never hardcoded). A reactive change wakes this IMMEDIATELY
    // via signal_work; the timeout only bounds how long an idle loop re-checks
    // for work and lets bounded test runs terminate.
    const auto idle_timeout = std::chrono::microseconds(
        static_cast<long>(1000000.0f / target_frame_rate()));
    {
        std::unique_lock<std::mutex> lock(work_mutex_);
        work_cv_.wait_for(lock, idle_timeout, [this] { return work_pending_; });
        work_pending_ = false;
    }

    // D4o: drain PLATFORM events (resize, input) that arrived while idle — the
    // event-wake seam. wait_for_event(0) is a NON-BLOCKING check on a real
    // backend (Wayland: poll the display fd with 0 timeout; Win32: peek the
    // message queue) and a no-op on a headless fake (returns false, so the
    // reactive cv wake above still carries the loop — test_d4_wake undisturbed).
    // A delivered event is dispatched and marks the tree dirty, so the NEXT
    // frame re-layouts + re-renders at the window's (authoritative) size —
    // closing D4m's limit that a resize while idle went unnoticed. This is the
    // logic→render signal path the committed threading architecture
    // (ARCHITECTURE.md) is built on. No busy-wait: the cv above blocks; this is
    // a single non-blocking drain per idle period.
    if (window_ && window_->wait_for_event(0)) {
        window_->dispatch();
        if (root_) {
            root_->mark_dirty(); // platform state changed — repaint it
        }
    }
}

// D5h-3: request the app to close. Sets the flag and wakes the idle loop, so the
// next iteration's condition (!close_requested_) ends the loop and run() returns
// — the process can exit. Idempotent: once requested, it stays requested. The
// wake makes an idle loop notice IMMEDIATELY rather than at the next timeout.
void App::request_close() {
    close_requested_ = true;
    signal_work();
}

// D5b-4: route a pointer event to the component under the cursor. The root's
// parent is the window, whose window-space origin is (0,0) — the same anchor
// compute_damage(*root_, 0, 0) uses, so hit-testing and painting agree.
void App::dispatch_pointer(const PointerEvent& event) {
    if (root_) {
        dispatch_pointer_tree(*root_, event, 0.0f, 0.0f);
    }
}

// D5c-1: give keyboard focus to a component (null clears it). Focus is the app's
// to set — programmatically here; D5c-2 adds clicks / Tab traversal.
void App::focus(std::shared_ptr<Component> component) {
    focused_ = std::move(component);
}

// D5c-1: route a key event to the FOCUSED component's handler. With no focus,
// the event is dropped (nothing owns it yet). Tab traversal is D5c-2.
//
// D5h-3: the app's KEY INTERCEPTION seam (handle_key) runs FIRST — an app that
// consumes the event (a global quit key) stops it here, before focus routing.
void App::dispatch_key(const KeyEvent& event) {
    if (handle_key(event)) {
        return; // consumed by the app's global key binding
    }
    if (focused_ && focused_->on_key()) {
        focused_->on_key()(event);
    }
}

// D5d-3: route an IME composition event to the FOCUSED component's handler.
// With no focus, the event is dropped (nothing owns it yet) — the dispatch_key
// contract, applied to text composition. What the component DOES with the
// event (insert committed text, show the preedit) is the component's business.
void App::dispatch_text_input(const TextInputEvent& event) {
    if (focused_ && focused_->on_text_input()) {
        focused_->on_text_input()(event);
    }
}

// D5c-2: move focus to the NEXT focusable component in document order, wrapping
// from the last back to the first. With nothing focused, take the first.
void App::focus_next() {
    if (!root_) {
        return;
    }
    std::vector<std::shared_ptr<Component>> focusables;
    collect_focusables(root_, focusables);
    if (focusables.empty()) {
        return; // nothing focusable to move to
    }
    auto it = std::find(focusables.begin(), focusables.end(), focused_);
    if (it == focusables.end()) {
        focused_ = focusables.front(); // nothing focused yet
    } else {
        auto next = std::next(it);
        if (next == focusables.end()) {
            next = focusables.begin(); // wrap to the first
        }
        focused_ = *next;
    }
}

// D5c-2: move focus to the PREVIOUS focusable component, wrapping the other way.
// With nothing focused, take the last.
void App::focus_previous() {
    if (!root_) {
        return;
    }
    std::vector<std::shared_ptr<Component>> focusables;
    collect_focusables(root_, focusables);
    if (focusables.empty()) {
        return;
    }
    auto it = std::find(focusables.begin(), focusables.end(), focused_);
    if (it == focusables.end()) {
        focused_ = focusables.back(); // nothing focused yet
    } else if (it == focusables.begin()) {
        focused_ = focusables.back(); // wrap to the last
    } else {
        focused_ = *(std::prev(it));
    }
}

bool App::render_frame() {
    if (!root_ || !window_ || !backend_) {
        return false; // nothing to render, or nowhere to render it
    }
    // D4m-2: the window's configured size (from the compositor's configure
    // event, measured in D4m) is the RENDERING AUTHORITY. When the window
    // reports one, adopt it — overriding set_content_size — so a resize
    // re-layouts + full-repaints at the new size (the fresh-surface path below
    // does the heavy lifting). A headless fake window reports none
    // (content_size returns false), so set_content_size stands for tests.
    int win_w = 0;
    int win_h = 0;
    if (window_->content_size(win_w, win_h)) {
        content_width_ = win_w;
        content_height_ = win_h;
    }
    const int w = content_width_;
    const int h = content_height_;
    if (w <= 0 || h <= 0) {
        return false; // no content size set
    }

    // D5h-4: w/h are the LOGICAL content size — what the tree lays out at and
    // what the xaml declares. The window reports the device pixel ratio; the
    // SURFACE is rendered at PHYSICAL resolution (logical x ratio) so the
    // compositor displays the buffer 1:1 instead of UPSCALING a low-res one
    // (the blurry-text fix). A headless/fake window reports 1.0, so physical ==
    // logical and every pre-D5h-4 path is byte-identical.
    const float pixel_ratio = window_->pixel_ratio();
    const int pw = static_cast<int>(std::lround(w * pixel_ratio));
    const int ph = static_cast<int>(std::lround(h * pixel_ratio));

    // Lay out the tree at the LOGICAL size; the backend scales the canvas by
    // pixel_ratio so the logical tree maps onto the physical surface.
    root_->layout(static_cast<float>(w), static_cast<float>(h));

    // D4: the shader clock — elapsed time since run() started. Backends that
    // serve kShader and above bind this to effect time uniforms so animations
    // run on their own clock.
    const float time = std::chrono::duration<float>(
        std::chrono::steady_clock::now() - start_time_).count();

    // D5j-1: advance the animation timelines on this frame's clock BEFORE
    // layout/render. A press-spring progresses on real time here; advance_spring
    // marks the component dirty as it moves (so the damage region below covers
    // it) and clears animating when the spring settles (so the loop can idle).
    tick_animations(*root_, time);

    // D4k: the backend composition seam is the App's ONLY render path — the
    // App composes against Backend, never against a specific backend. Feature
    // gating is ENFORCED: the tree demands what it demands
    // (required_feature_level), the backend serves what it serves (supports).
    // An unservable tree is an honest refusal (one diagnostic, then no frame)
    // — never a silently degraded picture.
    const FeatureLevel required = required_feature_level();
    if (!backend_->supports(required)) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            std::fprintf(stderr,
                         "diesel: backend cannot serve this tree "
                         "(supports %d, tree demands %d) — refusing to "
                         "render a degraded frame\n",
                         static_cast<int>(backend_->feature_level()),
                         static_cast<int>(required));
        }
        return false;
    }
    // D4l: the PERSISTENT (retained) surface — created once (first frame or
    // resize), reused across frames. No per-frame reallocation: the backend
    // redraws only the damage region and RETAINS the rest.
    // D5h-4: the surface is PHYSICAL (pw x ph), so the retained-surface check
    // compares against the physical size — not the logical one.
    bool surface_fresh = false;
    if (!surface_ || surface_->width() != pw || surface_->height() != ph) {
        surface_ = backend_->make_surface(pw, ph);
        if (!surface_) {
            return false; // allocation failed — honest null
        }
        surface_fresh = true; // a brand-new surface holds NO retained pixels
    }

    // D4l: the damage region. A freshly-created surface (first frame or resize)
    // has nothing retained -> FULL repaint (even for CLEAN layers, or the
    // window blanks). Otherwise the damage is the union of the dirty/animating
    // layers' rects — dirty-only re-rendering.
    // The damage region is in the tree's LOGICAL coords (compute_damage walks
    // the layout bounds); the backend scales it by pixel_ratio. A fresh surface
    // full-repaints the whole LOGICAL extent (the scale maps it to the whole
    // physical surface).
    const Rect damage =
        surface_fresh
            ? Rect::make_xywh(0.0f, 0.0f, static_cast<float>(w),
                              static_cast<float>(h))
            : compute_damage(*root_, 0.0f, 0.0f);

    backend_->render(*root_, *surface_, time, damage, pixel_ratio);

    // D4h: after-paint clear — the tree is now rendered and clean, so the next
    // loop iteration idles instead of repainting an unchanged tree.
    clear_dirty_tree(*root_);

    // D5h-4: read back + present the PHYSICAL buffer (pw x ph) — the compositor
    // displays it 1:1, no upscaling. (The logical w/h sized the layout; the
    // physical pw/ph size the pixels.)
    std::vector<uint8_t> pixels(static_cast<size_t>(pw) * ph * 4);
    surface_->read_pixels(pixels.data(), pw * 4);

    // Hand the pixels to the window, then drain events.
    window_->present(pixels.data(), pw, ph);
    window_->dispatch();
    return true;
}

void App::run() {
    mount_view();

    if (!window_) {
        return; // headless: mounting the view is the whole job
    }
    if (!window_->create(content_width_, content_height_)) {
        return; // the window refused to map
    }

    // D5b-4: wire the window's pointer events into the App's dispatch. The
    // handler fires when the window delivers a pointer event (Wayland:
    // wl_pointer.button; a test fake: a queued event); the App hit-tests the
    // tree and routes it to the component under the cursor.
    window_->set_pointer_handler([this](const PointerEvent& event) {
        dispatch_pointer(event);
    });

    // D5j-5: wire the window's POINTER MOTION into the tracked pointer position
    // so the mouse-relative glass (the Vista shine/glow) follows the cursor.
    // Update the position, mark the tree dirty (the shader re-renders only on a
    // dirty tree), and wake the idle loop so the repaint happens at once. When
    // the mouse stops, no motion arrives, nothing is dirtied, and the loop idles
    // again — graceful idle holds.
    window_->set_motion_handler([this](float x, float y) {
        pointer_position() = {x, y};
        if (root_) {
            root_->mark_dirty();
        }
        signal_work();
    });

    // D5c-1: wire the window's key events into the App's dispatch. The handler
    // fires when the window delivers a key event (Wayland: wl_keyboard.key);
    // the App routes it to the focused component.
    window_->set_key_handler([this](const KeyEvent& event) {
        dispatch_key(event);
    });

    // D5d-3: wire the window's IME composition events into the App's dispatch.
    // The handler fires when the window delivers a composition event (Wayland:
    // zwp_text_input_v3.preedit_string/commit_string); the App routes it to the
    // focused component.
    window_->set_text_input_handler([this](const TextInputEvent& event) {
        dispatch_text_input(event);
    });

    // D5h-3: wire the window's CLOSE REQUEST into the App. When the compositor
    // asks to close (title-bar/taskbar close button, session logout), stop the
    // frame loop so the process can exit — the window is no longer a hostage.
    window_->set_close_handler([this] { request_close(); });

    // D4: the shader clock starts now; render_frame computes elapsed time from
    // this so the Compositor can animate effects on their own clock.
    start_time_ = std::chrono::steady_clock::now();

    // The frame loop (D4h: work-driven). max_frames_ bounds it for tests; -1
    // runs until the process ends. Each iteration renders ONLY when there is
    // work (some component dirty or animating); with no work the loop idles
    // gracefully instead of repainting an unchanged tree. Pacing of rendered
    // frames is delegated to the Scheduler (the vsync seam); with no Scheduler
    // we fall back to a fixed-interval sleep so the loop never spins.
    //
    // D4h-2: install the wake hook so a reactive prop change (Component::notify)
    // wakes the idle loop immediately via signal_work, making the idle
    // event-driven rather than a timer poll. Cleared on exit.
    wake_hook() = [this] { signal_work(); };

    // D4: monitor-rate vsync — pace to the END USER's probed refresh (capped
    // by any user setting), never a hardcoded 60/240. The interval feeds the
    // no-Scheduler fallback; an injected Scheduler remains the real vsync
    // authority.
    const auto frame_interval = std::chrono::microseconds(
        static_cast<long>(1000000.0f / target_frame_rate()));
    // D5h-3: the loop ALSO ends when a close is requested (request_close — the
    // window's close handler or a quit key), so an interactive app (-1 frames)
    // can actually be closed instead of running until the process is killed.
    for (int frame = 0;
         (max_frames_ < 0 || frame < max_frames_) && !close_requested_;
         ++frame) {
        if (has_work()) {
            render_frame(); // layout + raster + present + dispatch + clear dirty
            if (scheduler_) {
                scheduler_->wait_for_next_frame(); // the Scheduler owns pacing
            } else {
                std::this_thread::sleep_for(frame_interval); // no Scheduler: stopgap
            }
        } else {
            // Graceful idle (D4h-2): block until a reactive change signals work
            // or the idle timeout expires. Wait for an event — do not spin, do
            // not repaint. Input/resize events will join this wake path as the
            // loop grows real event sources.
            wait_for_work();
        }
    }

    wake_hook() = nullptr; // D4h-2: clear the hook so it doesn't outlive the loop
}

} // namespace diesel