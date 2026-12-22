// D5d-1 — the IME text-input SEAM: a composition event reaches a registered
// handler. D5b gave keyboard + pointer through the seam; this lands the THIRD
// input channel — text composition from an Input Method Editor. The Wayland
// text-input protocol (zwp_text_input_v3) delivers preedit_string (the
// composition in progress, e.g. the pinyin being typed) and commit_string (the
// finalized text, e.g. the hanzi); this rung pins the BACKEND-AGNOSTIC shape the
// whole IME path rides on — the same law as KeyEvent/PointerEvent: no protocol
// type crosses the seam.
//
// A fake window proves the contract: register a handler, deliver a composition
// event, the handler sees it. The real Wayland binding is D5d-2 (a live test).
//
// RED first: diesel::TextInputEvent does not exist and Window has no
// set_text_input_handler.
#include <diesel/input.hpp>
#include <diesel/window.hpp>

#include <cstdio>
#include <functional>
#include <string>

namespace {

// A fake window that delivers a simulated composition event through the seam.
class FakeWindow : public diesel::Window {
public:
    bool create(int, int) override { return true; }
    bool present(const uint8_t*, int, int) override { return true; }
    void dispatch() override {}

    void set_text_input_handler(
            std::function<void(const diesel::TextInputEvent&)> handler) override {
        text_input_handler_ = std::move(handler);
    }

    // Simulate the compositor delivering a composition event.
    void simulate_composition(const diesel::TextInputEvent& event) {
        if (text_input_handler_) {
            text_input_handler_(event);
        }
    }

private:
    std::function<void(const diesel::TextInputEvent&)> text_input_handler_;
};

} // namespace

int main() {
    int failures = 0;

    FakeWindow window;
    int received = 0;
    std::string preedit;
    std::string committed;

    window.set_text_input_handler([&](const diesel::TextInputEvent& e) {
        ++received;
        preedit = e.preedit;
        committed = e.committed;
    });

    // A composition IN PROGRESS: the pinyin preedit, nothing committed yet.
    window.simulate_composition(diesel::TextInputEvent{"ni'hao", ""});
    if (received != 1 || preedit != "ni'hao" || !committed.empty()) {
        std::fprintf(stderr,
                     "FAIL: preedit event not delivered (count=%d preedit='%s' "
                     "committed='%s')\n",
                     received, preedit.c_str(), committed.c_str());
        ++failures;
    }

    // A COMMIT: the finalized text (hanzi), no preedit. This is the IME's whole
    // point — composing CJK from latin input.
    window.simulate_composition(diesel::TextInputEvent{"", "\xe4\xbd\xa0\xe5\xa5\xbd"});
    if (received != 2 || !preedit.empty() ||
        committed != "\xe4\xbd\xa0\xe5\xa5\xbd") {
        std::fprintf(stderr,
                     "FAIL: commit event not delivered (count=%d preedit='%s' "
                     "committed='%s')\n",
                     received, preedit.c_str(), committed.c_str());
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d5d_ime: PASS (the text-input seam delivers a "
                    "composition event — preedit AND commit — to a registered "
                    "handler; backend-agnostic TextInputEvent)\n");
    }
    return failures == 0 ? 0 : 1;
}