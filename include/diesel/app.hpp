#ifndef DIESEL_APP_HPP
#define DIESEL_APP_HPP

#include <diesel/backend.hpp>
#include <diesel/scheduler.hpp>
#include <diesel/window.hpp>

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace diesel {

// Component is held by shared_ptr (the mounted view tree), so a forward
// declaration suffices in the header; app.cpp includes component.hpp for the
// full type. Window and Scheduler arrive as thin seams via the includes above.
// Backend arrives via backend.hpp — the generic seam header is Skia-free, and
// it is the App's ONLY render path (the legacy Renderer seam is retired).
class Component;

// D3: diesel::App — the backend/window-agnostic app shell, the boilerplate
// eater. A user derives from it, overrides the single mount_view() hook, and
// writes main(). The base swallows window creation, GPU/device acquisition,
// scheduler, fonts, event drain, and pacing — none of that belongs in app
// files. D3a scope: the headless core — mount_view() is the only hook and
// window()/backend()/scheduler() are headless stubs (null) until D4 injects
// real ones. App is abstract (mount_view is pure virtual), so it can never be
// instantiated directly — only derived.
class App {
public:
    virtual ~App() = default;

    // The one hook a user overrides: build/mount the view tree here.
    virtual void mount_view() = 0;

    // Run the app. Headless (no window): just mounts the view. With a window:
    // mounts, creates the window, then drives the frame loop — layout,
    // offscreen raster, present, event drain — paced and bounded by
    // max_frames_ (-1 = run until the process ends).
    void run();

    // Accessors. window()/backend()/scheduler() are null in headless mode.
    Window* window() const { return window_; }
    Backend* backend() const { return backend_; }
    Scheduler* scheduler() const { return scheduler_; }

    /// The mounted view tree (populated by mount_view via the protected root_).
    std::shared_ptr<Component> root() const { return root_; }

    /// The content size the frame loop lays out, rasterizes, and presents at.
    void set_content_size(int width, int height) {
        content_width_ = width;
        content_height_ = height;
    }

    /// Bound the frame loop to n frames (tests / headless CI). -1 = unlimited.
    void set_max_frames(int n) { max_frames_ = n; }

    // D5h-3: request the app to CLOSE. Sets the close flag and wakes the frame
    // loop, so the next iteration ends and run() returns — the process can exit.
    // Wired to the window's close handler in run() (the title-bar/taskbar close
    // button), and callable by an app's own logic (a quit key, a menu). Idempotent.
    void request_close();

    /// Whether a close has been requested (the frame loop checks this to stop).
    bool close_requested() const { return close_requested_; }

    // D4: monitor-rate vsync. Cap the frame pacing (Hz) — for the battery
    // saver who wants to stay BELOW the panel's rate. 0 (default) = no cap;
    // pacing then targets the probed monitor refresh. The effective target is
    // min(probed refresh, cap). See target_frame_rate().
    void set_max_frame_rate(float hz) { max_frame_rate_hz_ = hz; }

    // The computed frame-pacing target in Hz: min(probed monitor refresh, cap),
    // or a sane default when the refresh cannot be probed. NEVER hardcoded to
    // this box's panel — it reads the end user's value through the window seam
    // (the same law as fractional scaling). Exposed for tests/diagnostics;
    // run() derives its pacing interval from it.
    float target_frame_rate() const;

    // D4k: the backend composition seam. Inject a Backend (SkiaBackend today;
    // any Backend tomorrow) and the App renders through it — make_surface +
    // render + read_pixels. The render seam IS the backend (the legacy
    // Renderer seam is retired); feature gating is enforced (see
    // required_feature_level). The App never owns it.
    void set_backend(Backend* backend) { backend_ = backend; }

    /// The highest feature tier the mounted tree DEMANDS: kFlatFill for plain
    /// fills, kTransform if any layer carries a transform, kRuntimeShader if
    /// any layer carries a runtime shader effect. render_frame checks this
    /// against the backend's supports() and refuses honestly when the backend
    /// cannot serve the tree.
    FeatureLevel required_feature_level() const;

    // D5c-2: the component currently holding keyboard focus (null = none).
    std::shared_ptr<Component> focused() const { return focused_; }

    // D5c-2: move focus to the NEXT focusable component in document order
    // (wrapping from the last back to the first). With nothing focused, focuses
    // the first. This is the tab-index mechanism; the TAB KEY binding that calls
    // it is a refinement (needs a neutral key code + modifier state).
    void focus_next();

    // D5c-2: move focus to the PREVIOUS focusable component (wrapping the other
    // way). The future Shift-Tab binding calls this.
    void focus_previous();

protected:
    // D3b: constructor injection. All three default to nullptr, so a headless
    // app (D3a) still constructs with App(); a D4 app injects a real
    // window/backend/scheduler. The App never owns these — it borrows them.
    // D4k: the render seam is Backend (the legacy Renderer seam is retired) —
    // the App renders through the backend, never through a backend's types.
    App(Window* window = nullptr, Backend* backend = nullptr,
        Scheduler* scheduler = nullptr)
        : window_(window), backend_(backend), scheduler_(scheduler) {}

    /// Render exactly one frame: lay out root_, rasterize it offscreen through
    /// the backend, present the pixels to the window, drain events. Returns
    /// false if anything required is missing. The frame loop's unit of work.
    bool render_frame();

    /// The mounted view tree. mount_view() (the user's override) populates this;
    /// the frame loop renders it.
    std::shared_ptr<Component> root_;

    /// D5c-1: give keyboard focus to `component`. The App routes key events to
    /// the focused component (its set_on_key handler). Focus is set by the app's
    /// own logic — programmatically here, and (in D5c-2) by clicks / Tab
    /// traversal. Passing a null component clears focus.
    void focus(std::shared_ptr<Component> component);

    // D5h-3: the KEY INTERCEPTION seam. Called for EVERY key event BEFORE it is
    // routed to the focused component. Return true to CONSUME the event (skip
    // focused routing); false to let it route normally. This is where an app
    // binds GLOBAL keys — the storybook overrides it to bind Escape/Q to
    // request_close(). The engine stays product-agnostic: it never decides WHICH
    // key means quit, only that an app MAY intercept before focus routing.
    virtual bool handle_key(const KeyEvent& event) {
        (void)event;
        return false;
    }

private:
    // D4h: does ANY component in the tree need work this frame — dirty (needs a
    // re-render) or animating (a shader effect wants continuous frames)? The
    // frame loop renders ONLY when this is true and idles gracefully when false.
    // Walks root_; defined in app.cpp where Component is complete.
    bool has_work() const;

    // D4h-2: the reactive wake. The idle loop blocks on work_cv_ until a
    // reactive prop change calls signal_work() (via the wake hook Component::
    // notify fires) or the idle timeout expires. work_pending_ is the cv
    // predicate; signal_work() sets it and notifies, wait_for_work() blocks on
    // it. This makes the loop event-driven: a prop change wakes it at once,
    // not on the next timer poll.
    void signal_work();
    void wait_for_work();

    // D5b-4: dispatch a POINTER event — hit-test the mounted tree in window
    // space and route it to the component under the cursor (its set_on_pointer
    // handler). Registered as the window's pointer handler in run(). Keyboard
    // routing is deliberately absent: it needs focus, which is D5c.
    void dispatch_pointer(const PointerEvent& event);

    // D5c-1: dispatch a KEY event — route it to the FOCUSED component (its
    // set_on_key handler). Registered as the window's key handler in run().
    // Tab-indexing / traversal is D5c-2; this just delivers to focused_.
    void dispatch_key(const KeyEvent& event);

    // D5d-3: dispatch an IME COMPOSITION event — route it to the FOCUSED
    // component (its set_on_text_input handler). Registered as the window's
    // text-input handler in run(). The dispatch_key pattern, applied to text
    // composition: preedit + committed travel together in one TextInputEvent.
    void dispatch_text_input(const TextInputEvent& event);

    // D5c-1: the component currently holding keyboard focus (null = none).
    std::shared_ptr<Component> focused_;

    // D5h-3: set by request_close() (the window's close handler, a quit key, or
    // the app's own logic); the frame loop checks it to stop. Single-threaded UI
    // loop — no lock needed (the close handler fires during dispatch on this
    // thread).
    bool close_requested_ = false;

    std::mutex work_mutex_;
    std::condition_variable work_cv_;
    bool work_pending_ = false;

    Window* window_ = nullptr;
    Scheduler* scheduler_ = nullptr;

    // D4k: the backend composition seam — the App's ONLY render path (the
    // legacy Renderer seam is retired). render_frame renders through it:
    // make_surface + render + read_pixels. The App borrows it — never owns it.
    Backend* backend_ = nullptr;

    // D4l: the PERSISTENT (retained) surface — created once (first frame or
    // resize), reused across frames. render_frame renders damage regions into
    // it; the rest of its pixels are RETAINED (no per-frame reallocation, no
    // full clear). The App owns it.
    std::unique_ptr<Surface> surface_;

    int content_width_ = 0;
    int content_height_ = 0;
    int max_frames_ = -1; // -1 = unlimited (run until the process ends)

    // D4: the shader clock's origin — set when run() starts. render_frame
    // computes elapsed time from it and hands it to the backend, so the
    // Compositor (which the backend composes) can bind u_time and effects
    // animate on their own clock.
    std::chrono::steady_clock::time_point start_time_;

    // D4: monitor-rate vsync. The user's frame-rate cap (Hz); 0 = no cap. The
    // effective pacing target is min(probed refresh, this) — see
    // target_frame_rate().
    float max_frame_rate_hz_ = 0.0f;
};

} // namespace diesel

#endif // DIESEL_APP_HPP