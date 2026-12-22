// D4h-2 — the reactive wake: a prop change wakes the idle frame loop. This is
// the "event-driven" half of the event-driven loop. D4h-1 made the loop idle
// gracefully, but it idles by POLLING on a timer. Here a reactive prop change
// (Signal -> Component::notify) wakes the blocked loop IMMEDIATELY via a wake
// hook the App installs, instead of waiting for the next idle timeout. Proven
// two ways:
//   1. DETERMINISTIC — notify() invokes the wake hook (the bridge to the loop)
//      AND marks the component dirty;
//   2. INTEGRATION (threaded) — a CLEAN tree idles (it would render nothing);
//      a prop change from another thread wakes the loop and triggers a render.
//
// RED first: diesel::wake_hook() does not exist yet, so the deterministic part
// fails to compile — the wake bridge is not wired.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/signal.hpp>
#include <diesel/window.hpp>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>

// Counts presents so we can see the wake produce a render.
class CountingWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { ++presents; return true; }
    void dispatch() override {}
    int presents = 0;
};

// A CLEAN tree (cleared dirty in mount_view) that observes a prop. With no wake,
// the loop idles forever and presents stays 0; a prop change must wake it into a
// render. The prop is passed in and OUTLIVES the app (lifetime law: the
// component must be destroyed before the signal it observes).
class WakeApp : public diesel::App {
public:
    WakeApp(diesel::Window* w, diesel::Backend* b, diesel::Signal<int>* prop)
        : App(w, b), prop_(prop) {}
    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF0000FFu);
        root_->set_width(64.0f);
        root_->set_height(64.0f);
        root_->clear_dirty();   // clean: the loop will idle, rendering nothing
        root_->observe(*prop_); // a prop change will wake it
    }

private:
    diesel::Signal<int>* prop_;
};

int main() {
    int failures = 0;

    // 1. DETERMINISTIC: notify invokes the wake hook AND marks dirty.
    {
        bool woke = false;
        diesel::wake_hook() = [&] { woke = true; }; // the App installs this in run()
        diesel::Signal<int> prop(0);                // signal FIRST (outlives comp)
        auto comp = std::make_shared<diesel::Component>();
        comp->clear_dirty();
        comp->observe(prop);

        prop.set(1); // -> notify -> mark_dirty + wake_hook

        if (!woke) {
            std::fprintf(stderr,
                         "FAIL: notify did not invoke the wake hook — the "
                         "reactive->loop bridge is not wired\n");
            ++failures;
        }
        if (!comp->is_dirty()) {
            std::fprintf(stderr, "FAIL: notify did not mark the component dirty\n");
            ++failures;
        }
        diesel::wake_hook() = nullptr; // clear so we don't leak into other tests
    }

    // 2. INTEGRATION (threaded): a clean tree idles; a prop change from another
    //    thread wakes the loop and triggers a render.
    {
        CountingWindow window;
        diesel::SkiaBackend backend;
        diesel::Signal<int> prop(0); // OUTLIVES the app (lifetime law)
        {
            WakeApp app(&window, &backend, &prop);
            app.set_content_size(64, 64);
            app.set_max_frames(10); // bounded; idle iterations are ~16ms each

            std::thread loop([&] { app.run(); });

            // Let the loop reach idle (clean tree -> it idles, rendering
            // nothing), then wake it with a prop change from THIS thread.
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            prop.set(1); // -> notify -> wake_hook -> signal_work -> cv notify

            loop.join();
        } // app + root_ destroyed here: unregister from prop BEFORE prop dies

        if (window.presents < 1) {
            std::fprintf(stderr,
                         "FAIL: prop change did not wake the idle loop into a "
                         "render (presents=%d) — a clean tree should render ONLY "
                         "when woken\n",
                         window.presents);
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_wake: PASS (reactive wake: notify -> hook + dirty; "
                    "prop change woke the idle loop into a render)\n");
    }
    return failures == 0 ? 0 : 1;
}