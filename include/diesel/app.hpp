#ifndef DIESEL_APP_HPP
#define DIESEL_APP_HPP

#include <diesel/scheduler.hpp>
#include <diesel/window.hpp>

namespace diesel {

// Renderer is heavy (pulls in Skia via renderer.hpp); the App only ever holds
// a pointer to it, so forward-declare rather than include. Window/Scheduler
// arrive as thin seams via the includes above.
class Renderer;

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
    // D3b: constructor injection. All three default to nullptr, so a headless
    // app (D3a) still constructs with App(); a D4 app injects a real
    // window/renderer/scheduler. The App never owns these — it borrows them.
    App(Window* window = nullptr, Renderer* renderer = nullptr,
        Scheduler* scheduler = nullptr)
        : window_(window), renderer_(renderer), scheduler_(scheduler) {}

private:
    Window* window_ = nullptr;
    Renderer* renderer_ = nullptr;
    Scheduler* scheduler_ = nullptr;
};

} // namespace diesel

#endif // DIESEL_APP_HPP