#ifndef DIESEL_SCHEDULER_HPP
#define DIESEL_SCHEDULER_HPP

namespace diesel {

// D3b seam: the abstract scheduler the App uses to drive work (frames, timers,
// tasks). A later rung supplies the real implementation. D3b keeps this a thin
// polymorphic base so the App stays headless-testable. The real interface
// (schedule/tick/pacing) lands with the frame loop.
class Scheduler {
public:
    virtual ~Scheduler() = default;
};

} // namespace diesel

#endif // DIESEL_SCHEDULER_HPP