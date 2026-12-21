#ifndef DIESEL_SCHEDULER_HPP
#define DIESEL_SCHEDULER_HPP

namespace diesel {

// D3b seam: the abstract scheduler the App uses to drive work (frames, timers,
// tasks). D4 frame loop: the pacing contract lands here — the App delegates all
// frame pacing to wait_for_next_frame() instead of sleeping on its own clock. A
// real implementation aligns to vsync (e.g. Wayland wl_surface.frame callbacks);
// the App stays headless-testable against a counting fake. schedule/tick arrive
// only when a failing test demands them.
class Scheduler {
public:
    virtual ~Scheduler() = default;

    // Pace the frame loop: block until the next frame's presentation deadline.
    // The App calls this once per rendered frame. Pure virtual so every
    // Scheduler defines its own pacing — no silent no-ops that spin the loop.
    virtual void wait_for_next_frame() = 0;
};

} // namespace diesel

#endif // DIESEL_SCHEDULER_HPP