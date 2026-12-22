#ifndef DIESEL_COMPONENT_HPP
#define DIESEL_COMPONENT_HPP

#include <yoga/Yoga.h>

#include <diesel/accessibility.hpp>
#include <diesel/input.hpp>
#include <diesel/rect.hpp>
#include <diesel/signal.hpp>
#include <diesel/transform.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace diesel {

// D5h-3: the TEXT-MEASUREMENT seam. Component's Yoga measure function needs the
// glyph extent of a text run at a given font size, but Component is deliberately
// Skia-free (the multi-backend law). The active BACKEND installs a measurer here
// (the Skia backend measures with SkFont); with none installed (headless tests,
// a backend without text support) the measure function falls back to a
// length-based approximation. STATIC (one per process, like wake_hook()): the
// backend sets it once at load; the layout path reads it on every measure.
struct TextMetrics {
    float width;  ///< advance width of the glyph run at `font_size`
    float height; ///< glyph-run height (ascent+descent) at `font_size`
};

inline std::function<TextMetrics(const std::string& text, float font_size)>&
text_measurer() {
    static std::function<TextMetrics(const std::string&, float)> measurer;
    return measurer;
}

// D5j-5: the POINTER POSITION in window space — the foundation for the
// mouse-relative glass (the Vista-style shine/glow tracks the cursor relative
// to each layer, so the shader needs to know where the cursor IS). The
// App/window UPDATES it from pointer motion; the painter BINDS it to any effect
// declaring u_mx/u_my (findUniform-guarded, like u_time/u_press/u_ox). STATIC
// (one pointer per process), the same pattern as text_measurer(): read at paint
// time, never per-component state — the shader localizes it against the layer's
// own u_ox/u_oy/u_w/u_h. (0,0) until a motion event arrives.
inline std::pair<float, float>& pointer_position() {
    static std::pair<float, float> position{0.0f, 0.0f};
    return position;
}

// A node in diesel's UI tree. Owns one Yoga node for layout; children are held
// by shared_ptr and mirrored onto the Yoga tree in document order (append at
// the END — visual order must match declaration order).
//
// D4g: Component is also a Subscriber — the reactive bridge. It can observe
// Signals (props); when one changes, notify() fires and marks the component
// dirty ("update a prop -> triggers your repaint"). The wake/loop half of that
// sentence lands in D4h.
//
// D1 scope: layout only. Painting, events, and the full reactive system land in
// later rungs; this class deliberately stays minimal until a failing test
// demands more.
class Component : public Subscriber, public std::enable_shared_from_this<Component> {
public:
    Component();
    ~Component();

    Component(const Component&) = delete;
    Component& operator=(const Component&) = delete;

    /// Append `child` to this component's children (document order == visual
    /// order). No-op if `child` is null.
    void add_child(std::shared_ptr<Component> child);

    /// Remove EVERY child: empties children() and detaches each child from the
    /// Yoga tree (YGNodeRemoveAllChildren), clearing their parent links. Marks
    /// this component dirty (structure changed -> re-layout/re-render). The
    /// children themselves are NOT destroyed here — the caller's shared_ptrs
    /// keep them alive (a removed child can be re-added later). This is the
    /// storybook shell's content-swap primitive: it keeps a canvas's identity
    /// while replacing its content, which rebuilding the whole tree inside a
    /// pointer handler cannot (the old tree — including the handler's own row —
    /// would be destroyed mid-hit-test-walk).
    void clear_children();

    // Minimal style setters (D1). More arrive with the compositor.
    void set_width(float width);
    void set_height(float height);
    void set_flex_grow(float grow);

    // D5f-2: flex DIRECTION + GAP — the XAML dialect's Column/Row element
    // names encode direction (they lower to this); gap is the spacing between
    // children along the main axis. The gap is applied to BOTH Yoga gutters:
    // for a single-axis flex container the cross-axis gap is inert, so ONE
    // setter serves Column and Row alike (the legacy diesel-calc precedent —
    // proven in its UI, never re-derived). Semantics -> Yoga, dirty on set.
    void set_direction(YGFlexDirection direction);
    YGFlexDirection direction() const {
        return YGNodeStyleGetFlexDirection(node_);
    }

    void set_gap(float gap);
    float gap() const { return gap_; }

    /// Compute layout for this subtree. `width`/`height` are the available
    /// space in px; read the computed bounds back via x()/y()/width()/height().
    void layout(float width, float height);

    // Computed bounds after layout(). Parent-relative for now; window-space
    // accumulation across ancestors arrives with the compositor (D2).
    float x() const;
    float y() const;
    float width() const;
    float height() const;

    const std::vector<std::shared_ptr<Component>>& children() const {
        return children_;
    }

    // D2 (compositor): z-order and per-layer paint (0xAARRGGBB). Both are
    // compositor concerns stored on the component; z is NOT a Yoga concept
    // (the compositor sorts by it), color is converted at draw time.
    void set_z(float z) { z_ = z; dirty_ = true; }
    float z() const { return z_; }

    void set_color(uint32_t argb) { color_ = argb; dirty_ = true; }
    uint32_t color() const { return color_; }

    // D5a: the component's TEXT label (empty = no text). Painted by the backend
    // (SkiaLayerPainter draws it via SkFont/SkTextBlob); the string itself is
    // backend-agnostic data, so it crosses the LayerPainter seam cleanly. This
    // is the foundation every labeled Carb component (button, text input, list)
    // sits on. A setter marks dirty — text is a paint-affecting property.
    //
    // D5h-3: the FIRST non-empty text also installs the Yoga measure function
    // (auto-sizing: the node sizes to its glyphs) and dirties the Yoga node so a
    // text change re-measures. Containers never carry text, so they never get a
    // measure func (which would make Yoga skip their children).
    void set_text(const std::string& text);
    const std::string& text() const { return text_; }

    /// The text's paint color (0xAARRGGBB). Defaults to opaque BLACK so text is
    /// visible against the default white backdrop; a component library sets it
    /// explicitly per component. Marked dirty on change (it affects paint).
    void set_text_color(uint32_t argb) { text_color_ = argb; dirty_ = true; }
    uint32_t text_color() const { return text_color_; }

    // D5h-3: the TEXT SIZE (font size) in layout pixels. This is what the
    // measure function sizes the node to (height = text_size/0.6, so the
    // painter's font — bounds.height()*0.6 — lands exactly on text_size) and
    // what the backend paints glyphs at. Default 16. Changing it re-measures
    // the node (Yoga dirty) and repaints.
    void set_text_size(float size);
    float text_size() const { return text_size_; }

    // D5b-4: the POINTER input handler. The App hit-tests pointer events
    // (window space) and invokes this on the component under the cursor — this
    // is how a Carb button learns it was clicked. Empty = the component does not
    // handle pointer input (the event is geometrically consumed but ignored).
    // Distinct from the reactive Signal core: this is imperative input, not a
    // prop subscription.
    void set_on_pointer(std::function<void(const PointerEvent&)> handler) {
        pointer_handler_ = std::move(handler);
    }
    const std::function<void(const PointerEvent&)>& pointer_handler() const {
        return pointer_handler_;
    }

    // D5c-1: the KEYBOARD input handler. The App routes key events to the
    // FOCUSED component and invokes this on it — this is how a Carb text input
    // learns a key was pressed. Empty = the component does not handle keys (the
    // event is routed but ignored). Like set_on_pointer: imperative input, not a
    // prop subscription.
    void set_on_key(std::function<void(const KeyEvent&)> handler) {
        key_handler_ = std::move(handler);
    }
    const std::function<void(const KeyEvent&)>& on_key() const {
        return key_handler_;
    }

    // D5d-3: the TEXT-COMPOSITION input handler. The App routes IME composition
    // events to the FOCUSED component and invokes this on it — this is how a
    // Carb text input learns what the IME is composing (preedit) or finalized
    // (committed). Empty = the component does not handle composition (the event
    // is routed but ignored). Like set_on_key: imperative input, not a prop
    // subscription.
    void set_on_text_input(
            std::function<void(const TextInputEvent&)> handler) {
        text_input_handler_ = std::move(handler);
    }
    const std::function<void(const TextInputEvent&)>& on_text_input() const {
        return text_input_handler_;
    }

    // D5e-1: ARIA-style ACCESSIBILITY semantics. `role` is the ARIA role
    // spelling ("button", "textbox", "list", "listitem", "text", ...); empty =
    // none. `label` is the accessible name. States are ARIA-style NAMED
    // BOOLEAN properties ("editable", "multiline", "checked", "selected",
    // "disabled", ...); an unset state reads false (the lookup is total).
    // Accessibility metadata is NOT paint: the setters do NOT mark dirty. The
    // platform bridge (D5e-3: AT-SPI on Linux) consumes these; the engine
    // itself never interprets them (no product knowledge — the ARIA vocabulary
    // is the wire format, not an enum to police).
    void set_role(const std::string& role) { role_ = role; }
    const std::string& role() const { return role_; }

    void set_label(const std::string& label) { label_ = label; }
    const std::string& label() const { return label_; }

    void set_state(const std::string& name, bool value) {
        states_[name] = value;
    }
    bool state(const std::string& name) const {
        auto it = states_.find(name);
        return it != states_.end() && it->second;
    }
    const std::map<std::string, bool>& states() const { return states_; }

    // D5e-2: this component's ACCESSIBILITY SNAPSHOT — its ARIA semantics
    // (D5e-1) plus its children's, recursively, in DOCUMENT order. A VALUE
    // copy: mutating the tree afterwards does not disturb a taken snapshot.
    // The platform bridge (D5e-3: AT-SPI on Linux) consumes this; the engine
    // never interprets it.
    AccessibleNode accessible_node() const;

    // D5c-2: whether this component can take keyboard focus. Focus traversal
    // (focus_next/focus_previous) walks the FOCUSABLE components in document
    // order; a non-focusable component is skipped. Default false — only
    // interactive components (a Carb button, text input) opt in.
    void set_focusable(bool focusable) { focusable_ = focusable; }
    bool is_focusable() const { return focusable_; }

    /// Take this component out of Yoga's flow and pin it at (x, y) — the
    /// compositor's tool for overlapping layers.
    void set_absolute_position(float x, float y);

    // D2b (compositor): a 2D affine transform applied around the layer's
    // center. D4k-3: diesel's OWN Transform type — the public API no longer
    // leaks a backend's matrix (SkMatrix was the leak); the compositor
    // converts to the backend's representation at draw time. Default-constructed
    // Transform is the identity (no transform).
    void set_transform(const Transform& transform) {
        transform_ = transform;
        dirty_ = true;
    }
    const Transform& transform() const { return transform_; }

    // D4p-1: the layer's PAINTED extent — the bounding box of its layout rect
    // after the transform is applied around its center (the painter's center-
    // pivot model: translate(center) -> concat(M) -> translate(-center)). For an
    // identity transform this equals the layout bounds; a rotated/skewed layer
    // paints PAST them, so the damage region must cover THIS, not the layout
    // bounds. The App's damage region (compute_damage) and the compositor's
    // damage-skip test both read it, so the retained model repaints exactly what
    // a transform paints (the D4l known limitation, closed).
    Rect painted_bounds() const;

    // D2c (compositor): a per-layer SkSL shader source. Effects are DATA —
    // an editable, hot-reloadable string the compositor compiles at draw time
    // (SkRuntimeEffect) and binds as the paint shader. Empty = flat color fill.
    void set_effect(const std::string& sksl) {
        effect_ = sksl;
        dirty_ = true;
    }
    const std::string& effect() const { return effect_; }

    // D4 retained-mode frame loop — dirty tracking (the "pulse"). Retained mode
    // re-renders only DIRTY components, triggered by events (Gregory's
    // tick-is-not-the-frame principle: the pulse advances state, the heartbeat
    // presents pixels — never weld them). A fresh component is dirty (it needs
    // its first render); every property setter marks it dirty; the render path
    // clears it after painting. (The real dirty driver will be the signal-based
    // reactive system, post-ladder MVVM; until then setters mark explicitly.)
    bool is_dirty() const { return dirty_; }
    void mark_dirty() { dirty_ = true; }
    void clear_dirty() { dirty_ = false; }

    // D4h: whether this component wants CONTINUOUS frames — e.g. it carries a
    // time-animated shader effect. An animating component keeps the frame loop's
    // has_work() true, so shader animations keep presenting even while no logic
    // is dirty (the "shader effects run independently" half of the rendering
    // model). Explicit flag for now; deriving it from the effect's u_time
    // uniform is a later refinement. Setting it is a state change -> dirty.
    void set_animating(bool animating) { animating_ = animating; dirty_ = true; }
    bool is_animating() const { return animating_; }

    // D5j-1: the press-SPRING primitive — the seed of the AnimationRegistry.
    // A button's "depressed" state (the glass inner shadow) activates
    // INSTANTLY on press() and SPRINGS back along a bezier curve on release().
    // The engine had is_animating (keeps the loop rendering) and a shader clock
    // (u_time), but NO per-component animated value; press_amount IS that
    // value, and advance_spring() walks the curve. The App's frame loop ticks
    // every springing component each frame, so the spring animates on real
    // time; when it completes the component stops animating and the loop idles
    // again (the graceful-idle law holds — a finished spring costs nothing).
    //
    // press_amount: 0 = at rest, 1 = fully depressed. The spring curve
    // (ease-out-back) OVERSHOOTS slightly below 0 mid-flight — the "spring" —
    // then settles at 0. Paint clamps what it needs (an inner shadow cannot be
    // negative); the raw value is exposed for effects that want the overshoot.
    void press() {
        press_amount_ = 1.0f;
        springing_ = false;
        set_animating(false); // a static depressed state needs no continuous frames
    }

    /// Begin the spring-back (only if depressed). The first advance_spring()
    /// tick anchors the start time — the App owns the clock, not the Component.
    void release() {
        if (press_amount_ <= 0.0f) {
            return; // nothing to spring back from
        }
        springing_ = true;
        spring_start_ = -1.0f; // anchored on the first tick
        set_animating(true);   // continuous frames until the spring settles
    }

    float press_amount() const { return press_amount_; }
    bool is_springing() const { return springing_; }

    /// The spring's length in seconds — tunable in ONE place, never a magic
    /// number scattered through the loop (the Commander's "bezier-curve springs
    /// back up").
    static constexpr float spring_duration() { return 0.35f; }

    /// Advance the spring to time `now` (the App's shader clock). Anchors the
    /// start on the first call. Returns true while still springing; on
    /// completion snaps press_amount to 0 and stops animating. The App's frame
    /// loop calls this for every springing component each frame.
    bool advance_spring(float now);

    /// The spring curve (ease-out-back): press_amount across normalized time
    /// t in [0,1]. 1 at t=0, 0 at t=1, overshooting slightly below 0 in
    /// between — the spring. Non-linear by construction (a bezier, not a fade).
    static float spring_curve(float t);

    // D4g: the reactive bridge. Component is a Subscriber, so an observed Signal
    // that changes calls notify() — which marks this component dirty. That is
    // "update a prop -> triggers your repaint" at the component level.
    //
    // D4h-2: notify() ALSO fires the wake hook (installed by App::run), so a
    // reactive change wakes the blocked idle loop immediately instead of waiting
    // for the next idle-timeout poll. With no App running the hook is empty and
    // the component just marks dirty. Waking the loop is the D4h-2 half.
    void notify() override {
        mark_dirty();
        auto& hook = wake_hook();
        if (hook) {
            hook();
        }
    }

    // Subscribe this component to a reactive prop: when `signal` changes,
    // notify() fires and marks the component dirty. The observable is recorded
    // via unregisterFrom() so ~Subscriber detaches on destruction (no dangling
    // observer) — WHICH MEANS the component must be destroyed before the signal
    // it observes. Template on T so any Signal<T> can be observed.
    template<typename T>
    void observe(Signal<T>& signal) {
        signal.addSubscriber(this);
        unregisterFrom(&signal);
    }

    /// Escape hatch to the underlying Yoga node (for the compositor and
    /// advanced layout). Encapsulation may tighten in a later rung.
    YGNodeRef yoga_node() const { return node_; }

private:
    YGNodeRef node_;
    std::vector<std::shared_ptr<Component>> children_;
    std::weak_ptr<Component> parent_;
    float z_{0.0f};
    uint32_t color_{0xFFFFFFFFu};   // opaque white until a paint is set
    std::string text_;              // D5a: empty = no text label
    uint32_t text_color_{0xFF000000u}; // D5a: black text, visible on white
    float text_size_{16.0f};        // D5h-3: font size (layout px)

    // D5h-3: the Yoga measure function for a TEXT leaf. Installed on the node
    // when set_text() first carries a non-empty string (a CONTAINER must never
    // get one — Yoga measures a node with a measure func and SKIPS its children,
    // so a measure func on a Column/Row would collapse the tree). Reads the
    // Component back via the node's Yoga context. Returns the glyph extent:
    // width from the backend's text_measurer() (or a length-based fallback),
    // height = text_size/0.6 so the painter's font lands on text_size.
    static YGSize text_measure_func(YGNodeConstRef node, float width,
                                    YGMeasureMode width_mode, float height,
                                    YGMeasureMode height_mode);
    Transform transform_;         // identity until a transform is set
    std::string effect_;          // empty SkSL = no runtime effect
    bool dirty_{true};            // fresh = needs its first render
    bool animating_{false};       // wants continuous frames (animated effect)
    float press_amount_{0.0f};    // D5j-1: 0 = at rest, 1 = fully depressed
    bool springing_{false};       // D5j-1: spring-back in flight
    float spring_start_{-1.0f};   // D5j-1: spring start (anchored on first tick)
    bool focusable_{false};       // D5c-2: can take keyboard focus
    float gap_{0.0f};             // D5f-2: flex gap (mirrored onto Yoga)
    std::function<void(const PointerEvent&)> pointer_handler_; // D5b-4 input
    std::function<void(const KeyEvent&)> key_handler_;         // D5c-1 input
    std::function<void(const TextInputEvent&)>
        text_input_handler_; // D5d-3 input

    // D5e-1: ARIA-style accessibility semantics (the platform bridge consumes
    // these; the engine never interprets them).
    std::string role_;
    std::string label_;
    std::map<std::string, bool> states_;
};

} // namespace diesel

#endif // DIESEL_COMPONENT_HPP