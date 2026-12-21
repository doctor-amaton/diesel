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

    // The frame loop. max_frames_ bounds it for tests; -1 runs until the
    // process ends. Pacing is delegated to the Scheduler when one is injected
    // (the seam real vsync plugs into); with no Scheduler we fall back to
    // fixed-interval sleep so the loop never spins.
    const auto frame_interval = std::chrono::microseconds(16667); // ~60 FPS
    for (int frame = 0; max_frames_ < 0 || frame < max_frames_; ++frame) {
        render_frame();
        if (scheduler_) {
            scheduler_->wait_for_next_frame(); // the Scheduler owns pacing
        } else {
            std::this_thread::sleep_for(frame_interval); // no Scheduler: stopgap
        }
    }
}

} // namespace diesel