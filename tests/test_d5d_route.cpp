// D5d-3 — IME ROUTING: composition events reach the FOCUSED component's
// handler. D5d-1 pinned the seam (TextInputEvent + set_text_input_handler);
// D5d-2 bound the real Wayland text-input protocol; this rung routes what the
// binding receives to the focused component — the App's dispatch_key pattern
// (D5c-1) applied to text composition.
//
// HEADLESS (a fake window + SkiaBackend for the frame loop), so it runs in CI.
//
// RED first: Component has no set_on_text_input/on_text_input, and App::run()
// registers no text-input handler — a queued composition event is dropped.
#include <diesel/app.hpp>
#include <diesel/component.hpp>
#include <diesel/skia_backend.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// A fake window that queues composition events and delivers them on dispatch()
// (the KeyWindow pattern, D5c-1).
class TextInputWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }

    void dispatch() override {
        if (text_input_handler_) {
            for (const auto& e : pending_) {
                text_input_handler_(e);
            }
        }
        pending_.clear();
    }

    void set_text_input_handler(
            std::function<void(const diesel::TextInputEvent&)> handler) override {
        text_input_handler_ = std::move(handler);
    }

    void queue_text_input(const diesel::TextInputEvent& e) {
        pending_.push_back(e);
    }

private:
    std::function<void(const diesel::TextInputEvent&)> text_input_handler_;
    std::vector<diesel::TextInputEvent> pending_;
};

// A minimal app: a 64x64 root with a "text field" component that records
// composition events. mount_view() FOCUSES the field (unless told not to), so
// a delivered composition event must reach it.
class RouteApp : public diesel::App {
public:
    RouteApp(diesel::Window* w, diesel::Backend* b) : App(w, b) {}

    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_width(64.0f);
        root_->set_height(64.0f);

        auto field = std::make_shared<diesel::Component>();
        field->set_width(64.0f);
        field->set_height(30.0f);
        field->set_on_text_input([this](const diesel::TextInputEvent& e) {
            events_.push_back(e);
        });
        root_->add_child(field);

        if (focus_field_) {
            focus(field); // D5c: the field is the focused component
        }
    }

    bool focus_field_ = true;
    std::vector<diesel::TextInputEvent> events_;
};

int main() {
    int failures = 0;

    // A PREEDIT event and a COMMIT event reach the focused component, each with
    // BOTH fields intact (the preedit's committed field empty, the commit's
    // preedit field empty — the D5d-1 seam contract, routed end-to-end).
    {
        TextInputWindow window;
        diesel::SkiaBackend backend;
        RouteApp app(&window, &backend);
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        window.queue_text_input({"ni'hao", ""}); // composition in progress
        window.queue_text_input({"", "hanzi"});  // finalized text
        app.run();
        if (app.events_.size() != 2 ||
            app.events_[0].preedit != "ni'hao" ||
            app.events_[0].committed != "" ||
            app.events_[1].preedit != "" ||
            app.events_[1].committed != "hanzi") {
            std::fprintf(stderr,
                         "FAIL: a composition event did not reach the focused "
                         "component (count=%zu)\n",
                         app.events_.size());
            ++failures;
        }
    }

    // Selectivity: with NO focus, the events are DROPPED — routing goes to the
    // FOCUSED component, not to every component (the D5c-1 contract, pinned).
    {
        TextInputWindow window;
        diesel::SkiaBackend backend;
        RouteApp app(&window, &backend);
        app.focus_field_ = false;
        app.set_content_size(64, 64);
        app.set_max_frames(1);
        window.queue_text_input({"ni'hao", ""});
        app.run();
        if (!app.events_.empty()) {
            std::fprintf(stderr,
                         "FAIL: a composition event was routed with NO focus "
                         "(count=%zu)\n",
                         app.events_.size());
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d5d_route: PASS (IME composition events — preedit AND "
                    "commit — are routed to the focused component's handler, and "
                    "dropped when nothing is focused)\n");
    }
    return failures == 0 ? 0 : 1;
}