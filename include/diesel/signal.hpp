#ifndef DIESEL_SIGNAL_HPP
#define DIESEL_SIGNAL_HPP

// D4f — the reactive core, ported from legacy diesel-calc's ui/signal.hpp.
//
// This is a push-pull reactive system with AUTOMATIC dependency tracking, the
// same shape Vue/MobX/Solid use and the spine of diesel's MVVM future:
//
//   - A Signal<T> holds a value and a list of Subscriber observers.
//   - ObserverContext is a thread-local stack of the Subscriber currently being
//     notified. When Signal::get() runs inside that context, it registers the
//     signal with the current subscriber — so an Effect or Computed that reads
//     signals subscribes to them IMPLICITLY, with no manual wiring.
//   - Signal::set() notifies observers only when the value actually changed
//     (the unchanged-value guard: an idle frame must not repaint for nothing).
//
// HONEST LIFETIME NOTE (a known legacy smell, documented not hidden): observers
// are RAW, non-owning Subscriber* pointers. The mitigation is that a Subscriber
// unregisters itself from every observable it has seen in its destructor
// (~Subscriber -> unregisterFromAll). That covers the common case but is not a
// full ownership model — a subscriber outliving an observable (or destruction
// order between the two) is UB. Tightening this (weak refs / an owning graph)
// is post-ladder MVVM work; for the minimal core, faithful-and-proven wins.

#include <algorithm>
#include <functional>
#include <set>
#include <utility>
#include <vector>

namespace diesel {

class Subscriber; // forward: Observable references it before Subscriber is defined

// Anything a Subscriber can observe. Signal<T> and (later) Computed<T> implement
// this; the only contract is "remove this subscriber from my observer list."
class Observable {
public:
    virtual ~Observable() = default;
    virtual void removeSubscriber(Subscriber* s) = 0;
};

// An entity that observes signals. Component will extend this in D4g so a prop
// change can notify() it into marking itself dirty. The destructor unregisters
// from every observable recorded via unregisterFrom() — the raw-pointer safety
// valve described above.
class Subscriber {
public:
    virtual ~Subscriber() { unregisterFromAll(); }

    /// Called when an observed value changes. Pure virtual: every subscriber
    /// defines its own reaction (an Effect re-runs; a Component marks dirty).
    virtual void notify() = 0;

    /// Detach from every observable this subscriber has seen. Idempotent.
    void unregisterFromAll() {
        for (Observable* obs : observedSignals_) {
            if (obs) {
                obs->removeSubscriber(this);
            }
        }
        observedSignals_.clear();
    }

    /// Record `obs` as one to detach from later. (Named for the legacy API; it
    /// does not detach now — it books the unsubscribe for ~Subscriber.)
    void unregisterFrom(Observable* obs) {
        if (obs) {
            observedSignals_.insert(obs);
        }
    }

protected:
    std::set<Observable*> observedSignals_;
};

// Thread-local stack tracking which Subscriber is currently being notified or
// executing. Signal::get() reads this to auto-register dependencies. Thread-
// local because the UI loop is single-threaded per surface; a multi-threaded
// reactive graph would need per-thread isolation anyway.
struct ObserverContext {
    static thread_local std::vector<Subscriber*> stack;

    static void push(Subscriber* s) { stack.push_back(s); }
    static void pop() { stack.pop_back(); }
    static Subscriber* current() { return stack.empty() ? nullptr : stack.back(); }
};

inline thread_local std::vector<Subscriber*> ObserverContext::stack;

// RAII push/pop of the current subscriber. Effect::run() and (later)
// Computed::recompute() wrap their callback in this so every Signal::get()
// inside the callback registers the enclosing subscriber.
struct ScopedObservation {
    explicit ScopedObservation(Subscriber* s) { ObserverContext::push(s); }
    ~ScopedObservation() { ObserverContext::pop(); }
};

// The wake hook: the bridge from a reactive change to the frame loop. The App
// installs it during run() (pointing at its signal_work) so that when a
// component is marked dirty reactively (Component::notify), it can wake the
// blocked idle loop IMMEDIATELY instead of waiting for the next idle timeout.
//
// STATIC (not thread-local) on purpose: a prop change on ANY thread must be able
// to wake the loop thread — this is the cross-thread rendezvous (the clean
// descendant of legacy diesel-calc's RenderScheduler::get_active()). Empty when
// no App is running, in which case a component just marks dirty and the loop
// picks it up on its next check.
//
// HONEST LIMITATION: one hook per process. Concurrent Apps would clobber each
// other; diesel assumes a single UI loop per process (true today — one window,
// one loop). Multi-loop wake would need per-loop hooks threaded through the
// tree rather than a global.
inline std::function<void()>& wake_hook() {
    static std::function<void()> hook;
    return hook;
}

// A callback that re-runs whenever any signal it read changes. The constructor
// runs the callback ONCE (establishing the dependency graph); every later
// notify() re-runs it. This is the automatic-dependency proof: the callback's
// Signal::get() calls subscribe the Effect implicitly.
class Effect : public Subscriber {
public:
    using Callback = std::function<void()>;

    explicit Effect(Callback cb) : callback_(std::move(cb)) { run(); }

    /// Run the callback as the current subscriber, so reads auto-register.
    void run() {
        ScopedObservation observation(this);
        callback_();
    }

    void notify() override { run(); }

private:
    Callback callback_;
};

// A reactive value. set() pushes the new value to observers (only on change);
// get() pulls it and, inside an observation context, registers the caller.
template<typename T>
class Signal : public Observable {
public:
    explicit Signal(T initial) : value_(std::move(initial)) {}

    /// Push a new value. No-op (no notify) when the value is unchanged — the
    /// guard that keeps idle frames from repainting. Observers are copied before
    /// iteration so a subscriber that subscribes/unsubscribes mid-notify cannot
    /// corrupt the walk.
    void set(T newValue) {
        if (value_ != newValue) {
            value_ = std::move(newValue);
            auto observersCopy = observers_;
            for (Subscriber* subscriber : observersCopy) {
                subscriber->notify();
            }
        }
    }

    /// Pull the current value. Inside an observation context, registers this
    /// signal with the current subscriber (automatic dependency tracking).
    const T& get() const {
        Subscriber* currentSub = ObserverContext::current();
        if (currentSub) {
            currentSub->unregisterFrom(const_cast<Signal*>(this));
            if (std::find(observers_.begin(), observers_.end(), currentSub) ==
                observers_.end()) {
                observers_.push_back(currentSub);
            }
        }
        return value_;
    }

    /// Subscribe explicitly (no observation context needed). Component uses the
    /// implicit path via get(); this is the hand-wired escape hatch.
    void addSubscriber(Subscriber* s) { observers_.push_back(s); }

    void removeSubscriber(Subscriber* s) override {
        observers_.erase(std::remove(observers_.begin(), observers_.end(), s),
                         observers_.end());
    }

private:
    T value_;
    mutable std::vector<Subscriber*> observers_; // mutated by get()'s auto-register
};

} // namespace diesel

#endif // DIESEL_SIGNAL_HPP