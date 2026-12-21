#ifndef DIESEL_APP_HPP
#define DIESEL_APP_HPP

namespace diesel {

// Forward declarations: the App exposes these through its accessors. Window
// and Scheduler land in later rungs (D4+); Renderer exists (D1b) but is null in
// headless D3a. Pointers to incomplete types are all the accessors need.
class Window;
class Renderer;
class Scheduler;

// D3: diesel::App — the renderer/window-agnostic app shell, the boilerplate
// eater. A user derives from it, overrides the single mount_view() hook, and
// writes main(). The base swallows window creation, GPU/device acquisition,
// scheduler, fonts, event drain, and pacing — none of that belongs in app
// files. D3a scope: the headless core — mount_view() is the only hook and
// window()/renderer()/scheduler() are headless stubs (null) until D4 injects
// real ones. App is abstract (mount_view is pure virtual), so it can never be
// instantiated directly — only derived.
class App {
public:
    virtual ~App() = default;

    // The one hook a user overrides: build/mount the view tree here.
    virtual void mount_view() = 0;

    // Run the app. D3a (headless): no window/GPU/scheduler to set up — just
    // mounts the view. Real setup + event loop land in later rungs.
    void run();

    // Accessors. D3a (headless): null until D4 wires up a real window/renderer.
    Window* window() const { return window_; }
    Renderer* renderer() const { return renderer_; }
    Scheduler* scheduler() const { return scheduler_; }

protected:
    App() = default;

private:
    Window* window_ = nullptr;
    Renderer* renderer_ = nullptr;
    Scheduler* scheduler_ = nullptr;
};

} // namespace diesel

#endif // DIESEL_APP_HPP