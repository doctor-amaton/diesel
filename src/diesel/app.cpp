#include <diesel/app.hpp>

#include <diesel/component.hpp>
#include <diesel/renderer.hpp>
#include <diesel/window.hpp>

#include "include/core/SkCanvas.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkSurface.h"

#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

namespace diesel {
namespace {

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

// D4h: the renderer's after-paint clear — wipe dirty on every component once
// the tree has been rendered. Without this a rendered tree would stay dirty and
// the loop would repaint it every frame (no graceful idle).
void clear_dirty_tree(Component& component) {
    component.clear_dirty();
    for (const auto& child : component.children()) {
        clear_dirty_tree(*child);
    }
}

} // namespace

bool App::has_work() const { return root_ && any_work(*root_); }

bool App::render_frame() {
    if (!root_ || !renderer_ || !window_) {
        return false; // nothing to render, or nowhere to render it
    }
    const int w = content_width_;
    const int h = content_height_;
    if (w <= 0 || h <= 0) {
        return false; // no content size set
    }

    // Lay out the tree, then rasterize it offscreen through the renderer.
    root_->layout(static_cast<float>(w), static_cast<float>(h));
    const auto info = SkImageInfo::MakeN32Premul(w, h);
    auto surface = SkSurfaces::Raster(info);
    if (!surface) {
        return false;
    }
    surface->getCanvas()->clear(SK_ColorTRANSPARENT);
    renderer_->render(*root_, *surface->getCanvas());

    // D4h: after-paint clear — the tree is now rendered and clean, so the next
    // loop iteration idles instead of repainting an unchanged tree.
    clear_dirty_tree(*root_);

    // Read the pixels back and hand them to the window, then drain events.
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
    surface->readPixels(info, pixels.data(), w * 4, 0, 0);

    window_->present(pixels.data(), w, h);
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

    // The frame loop (D4h: work-driven). max_frames_ bounds it for tests; -1
    // runs until the process ends. Each iteration renders ONLY when there is
    // work (some component dirty or animating); with no work the loop idles
    // gracefully instead of repainting an unchanged tree. Pacing of rendered
    // frames is delegated to the Scheduler (the vsync seam); with no Scheduler
    // we fall back to a fixed-interval sleep so the loop never spins.
    const auto frame_interval = std::chrono::microseconds(16667); // ~60 FPS
    for (int frame = 0; max_frames_ < 0 || frame < max_frames_; ++frame) {
        if (has_work()) {
            render_frame(); // layout + raster + present + dispatch + clear dirty
            if (scheduler_) {
                scheduler_->wait_for_next_frame(); // the Scheduler owns pacing
            } else {
                std::this_thread::sleep_for(frame_interval); // no Scheduler: stopgap
            }
        } else {
            // Graceful idle: nothing dirty, nothing animating. Wait — do not
            // spin, do not repaint. A reactive prop change or input event marks
            // work and the next iteration renders. (Waking this wait
            // event-driven, instead of polling on a timer, is the D4h-2 refinement.)
            std::this_thread::sleep_for(frame_interval);
        }
    }
}

} // namespace diesel