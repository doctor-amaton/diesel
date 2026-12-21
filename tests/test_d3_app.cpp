// D3a — diesel::App is the boilerplate-eater: a subclass overrides exactly ONE
// hook (mount_view), is headless-constructible, and makes ZERO window/GPU calls
// in its own file. run() drives the lifecycle (headless: it just mounts). The
// base exposes window()/renderer()/scheduler() — null in headless D3a until D4
// injects real ones. This file is the ergonomic proof: it contains no window,
// no GPU, no scheduler, no event loop — just the hook and the view it builds.
//
// RED first: diesel::App does not exist.
#include <diesel/app.hpp>
#include <diesel/component.hpp>

#include <cstdio>
#include <memory>

// The subclass — zero boilerplate, just the one override and its view.
class TestApp : public diesel::App {
public:
    TestApp() = default;

    void mount_view() override {
        root_ = std::make_shared<diesel::Component>();
        root_->set_color(0xFF0000FFu);
        mounted_ = true;
    }

    bool mounted() const { return mounted_; }
    std::shared_ptr<diesel::Component> root() const { return root_; }

private:
    bool mounted_ = false;
    std::shared_ptr<diesel::Component> root_;
};

int main() {
    int failures = 0;

    TestApp app; // headless construction — zero boilerplate in this file
    app.run();   // base swallows setup and calls mount_view

    if (!app.mounted()) {
        std::fprintf(stderr, "FAIL: run() did not call mount_view()\n");
        ++failures;
    }
    if (!app.root()) {
        std::fprintf(stderr, "FAIL: mount_view() did not build the view tree\n");
        ++failures;
    }
    // Headless contract: no window/renderer/scheduler until D4 injects them.
    if (app.window() != nullptr) {
        std::fprintf(stderr, "FAIL: window() is not null in headless mode\n");
        ++failures;
    }
    if (app.renderer() != nullptr) {
        std::fprintf(stderr, "FAIL: renderer() is not null in headless mode\n");
        ++failures;
    }
    if (app.scheduler() != nullptr) {
        std::fprintf(stderr, "FAIL: scheduler() is not null in headless mode\n");
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d3_app: PASS (headless App, one hook, zero boilerplate)\n");
    }
    return failures == 0 ? 0 : 1;
}