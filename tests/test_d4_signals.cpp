// D4f — the reactive core: Signal<T> with AUTOMATIC dependency tracking. This
// is the engine of the dirty driver ("update a prop -> triggers your repaint").
// Ported from legacy diesel-calc's ui/signal.hpp — the push-pull reactive spine
// the new diesel is inheriting — cleaned for diesel: no <iostream> in a library
// header, C++20, diesel namespace. Proves the signature behaviors that make it
// Vue-like rather than a toy:
//   1. basic get/set;
//   2. automatic dependency tracking — an Effect that reads several signals
//      subscribes to them implicitly and re-runs when ANY of them changes;
//   3. the unchanged-value guard — set(same) does not notify (no wasted repaint);
//   4. explicit Subscriber observation — the exact interface Component will
//      implement in D4g so a prop change marks it dirty.
//
// RED first: diesel/signal.hpp does not exist yet, so the include fails to
// compile — the reactive core has not been ported.
#include <diesel/signal.hpp>

#include <cstdio>

namespace {

// A concrete Subscriber that counts notify() calls. This is the same interface
// Component implements in D4g; proving it here decouples the core from the tree.
class CountingSubscriber : public diesel::Subscriber {
public:
    void notify() override { ++notifies; }
    int notifies = 0;
};

} // namespace

int main() {
    int failures = 0;

    // 1. Basic get/set.
    {
        diesel::Signal<int> sig(10);
        if (sig.get() != 10) {
            std::fprintf(stderr, "FAIL: Signal<int> initial get != 10\n");
            ++failures;
        }
        sig.set(20);
        if (sig.get() != 20) {
            std::fprintf(stderr, "FAIL: Signal<int> get after set != 20\n");
            ++failures;
        }
    }

    // 2. Automatic dependency tracking: an Effect reading two signals is
    //    subscribed to BOTH implicitly and re-runs when either changes. No
    //    manual wiring — ObserverContext::current() registers the read.
    {
        diesel::Signal<int> a(10);
        diesel::Signal<int> b(20);
        int sum = 0;
        diesel::Effect effect([&]() { sum = a.get() + b.get(); });
        if (sum != 30) {
            std::fprintf(stderr, "FAIL: Effect initial sum != 30 (got %d)\n", sum);
            ++failures;
        }
        a.set(15);
        if (sum != 35) {
            std::fprintf(stderr,
                         "FAIL: after a.set(15) sum != 35 (got %d) — "
                         "auto-dependency did not re-run the Effect\n",
                         sum);
            ++failures;
        }
        b.set(5);
        if (sum != 20) {
            std::fprintf(stderr, "FAIL: after b.set(5) sum != 20 (got %d)\n", sum);
            ++failures;
        }
    }

    // 3. The unchanged-value guard: set(same value) must NOT notify, or every
    //    idle frame would repaint for nothing.
    {
        diesel::Signal<int> s(1);
        int runs = 0;
        diesel::Effect effect([&]() { (void)s.get(); ++runs; });
        if (runs != 1) {
            std::fprintf(stderr,
                         "FAIL: Effect should run once on construction (got %d)\n",
                         runs);
            ++failures;
        }
        s.set(1); // same value -> no re-run
        if (runs != 1) {
            std::fprintf(stderr,
                         "FAIL: set(same value) re-ran the Effect (runs=%d) — "
                         "unchanged-value guard missing\n",
                         runs);
            ++failures;
        }
        s.set(2); // different value -> re-run
        if (runs != 2) {
            std::fprintf(stderr,
                         "FAIL: set(new value) did not re-run the Effect (runs=%d)\n",
                         runs);
            ++failures;
        }
    }

    // 4. Explicit Subscriber observation — the D4g interface. A subscriber
    //    added by hand is notified on change, and NOT on an unchanged set.
    {
        diesel::Signal<int> sig(5);
        CountingSubscriber sub;
        sig.addSubscriber(&sub);
        sig.set(6);
        if (sub.notifies != 1) {
            std::fprintf(stderr,
                         "FAIL: explicit subscriber notified %d times, expected 1\n",
                         sub.notifies);
            ++failures;
        }
        sig.set(6); // unchanged -> no notify
        if (sub.notifies != 1) {
            std::fprintf(stderr,
                         "FAIL: set(same value) notified subscriber (notifies=%d)\n",
                         sub.notifies);
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_signals: PASS (Signal<T> reactive core: get/set, "
                    "auto-dependency tracking, unchanged-value guard, explicit "
                    "Subscriber observation)\n");
    }
    return failures == 0 ? 0 : 1;
}