#include <diesel/component.hpp>

namespace diesel {

Component::Component() : node_(YGNodeNew()) {
    // D5h-3: stash `this` on the Yoga node so the measure function (a C callback
    // with no `this`) can read this component's text/text_size back via
    // YGNodeGetContext. Set once at construction; the measure FUNC is installed
    // later, only when the node becomes a text leaf (set_text).
    YGNodeSetContext(node_, this);
}

Component::~Component() {
    // Yoga 3.2.2's YGNodeFree detaches this node from its owner (if any) and
    // clears its children's owners before deleting, so freeing a parent before
    // its children — the shared_ptr teardown order — is safe. Verified against
    // yoga/YGNode.cpp.
    YGNodeFree(node_);
}

void Component::add_child(std::shared_ptr<Component> child) {
    if (!child) {
        return;
    }
    child->parent_ = shared_from_this();
    children_.push_back(child);
    // Append at the END so Yoga's visual order matches document order.
    // Inherited invariant: index-0 insertion silently reverses every column
    // and row (the old n3ds demo's clock-on-button bug).
    YGNodeInsertChild(node_, child->yoga_node(), children_.size() - 1);
    dirty_ = true; // structure changed -> the parent needs re-layout/re-render
}

// D5i: remove every child. YGNodeRemoveAllChildren detaches each child's Yoga
// node from this owner (clearing its owner pointer), so the two trees never
// desync and a removed child's node is cleanly orphaned — safe to re-add later
// (YGNodeInsertChild re-parents it) and safe to destroy (~Component's YGNodeFree
// detaches from a now-null owner). The C++ children are released (their shared_
// ptrs drop; the caller may still hold them). Structure changed -> dirty.
void Component::clear_children() {
    YGNodeRemoveAllChildren(node_);
    for (auto& child : children_) {
        if (child) {
            child->parent_.reset();
        }
    }
    children_.clear();
    dirty_ = true;
}

// D5j-1: the spring curve — ease-out-back. The recovery overshoots slightly
// past the target then settles, which is what reads as a "spring" rather than a
// linear fade. Returns press_amount directly: 1 at t=0 (fully depressed), 0 at
// t=1 (at rest), dipping below 0 in between (the overshoot). c1 is the standard
// back-easing overshoot constant; the curve is a pure function of normalized
// time, so it is deterministic and testable (no hidden state).
float Component::spring_curve(float t) {
    constexpr float c1 = 1.70158f;
    constexpr float c3 = c1 + 1.0f;
    const float u = t - 1.0f;
    return -c3 * u * u * u - c1 * u * u;
}

// D5j-1: advance the spring-back to time `now` (the App's shader clock). The
// first call anchors the start (the App owns the clock, not the Component).
// Walks the curve until t >= 1, then snaps to rest and stops animating so the
// frame loop can idle again. Returns true while still springing.
bool Component::advance_spring(float now) {
    if (!springing_) {
        return false;
    }
    if (spring_start_ < 0.0f) {
        spring_start_ = now; // anchor on the first tick
    }
    const float t = (now - spring_start_) / spring_duration();
    if (t >= 1.0f) {
        press_amount_ = 0.0f;
        springing_ = false;
        set_animating(false); // settled: continuous frames no longer needed
        return false;
    }
    press_amount_ = spring_curve(t);
    mark_dirty(); // the depressed amount changed -> repaint this frame
    return true;
}

void Component::set_width(float width) {
    YGNodeStyleSetWidth(node_, width);
    dirty_ = true;
}

void Component::set_height(float height) {
    YGNodeStyleSetHeight(node_, height);
    dirty_ = true;
}

void Component::set_flex_grow(float grow) {
    YGNodeStyleSetFlexGrow(node_, grow);
    dirty_ = true;
}

// D5f-2: the XAML dialect's Column/Row lower to the flex direction; gap is
// applied to BOTH Yoga gutters (YGGutterAll — for a single-axis flex container
// the cross-axis gap is inert, so one setter serves both directions; the
// legacy diesel-calc precedent). The member mirrors the gap because
// YGNodeStyleGetGap's YGGutterAll readback is not part of Yoga's documented
// contract — the member is the total read.
void Component::set_direction(YGFlexDirection direction) {
    YGNodeStyleSetFlexDirection(node_, direction);
    dirty_ = true;
}

void Component::set_gap(float gap) {
    gap_ = gap;
    YGNodeStyleSetGap(node_, YGGutterAll, gap);
    dirty_ = true;
}

// D5h-3: setting the text label. The first NON-EMPTY text installs the Yoga
// measure function (auto-sizing). A measure func makes Yoga treat the node as a
// leaf and SKIP its children, so it is installed ONLY here (a text leaf) — never
// on a container, which would collapse the tree. The Yoga node is marked dirty
// when the text changes so the next layout re-measures it (Yoga caches
// measurements per node).
void Component::set_text(const std::string& text) {
    const bool changed = (text_ != text);
    text_ = text;
    dirty_ = true; // text is a paint-affecting property
    if (!text.empty() && !YGNodeHasMeasureFunc(node_)) {
        YGNodeSetMeasureFunc(node_, &Component::text_measure_func);
    }
    if (changed) {
        YGNodeMarkDirty(node_);
    }
}

// D5h-3: the font size. Changing it changes the measured line box, so the Yoga
// node is marked dirty to re-measure on the next layout.
void Component::set_text_size(float size) {
    if (text_size_ == size) {
        return;
    }
    text_size_ = size;
    dirty_ = true;
    YGNodeMarkDirty(node_);
}

// D5h-3: the Yoga measure function for a text leaf. Returns the glyph extent:
//   * height = text_size / 0.6 — the line box that makes the painter's font
//     (bounds.height()*0.6) land EXACTLY on text_size (the 0.6 font-to-line-box
//     ratio is the convention shared with SkiaLayerPainter::paint_text);
//   * width  = the glyph run's advance at text_size, from the backend's
//     text_measurer() when installed (real SkFont metrics), else a length-based
//     approximation (~0.5*font_size/char) so auto-sizing works headless.
// An empty text (or a lost context) measures to zero — not a text leaf.
YGSize Component::text_measure_func(YGNodeConstRef node, float width,
                                    YGMeasureMode width_mode, float height,
                                    YGMeasureMode height_mode) {
    (void)width;
    (void)width_mode;
    (void)height;
    (void)height_mode;
    Component* self = static_cast<Component*>(YGNodeGetContext(node));
    if (!self || self->text_.empty()) {
        return {0.0f, 0.0f};
    }
    const float line_height = self->text_size_ / 0.6f;
    float text_width = 0.0f;
    auto& measurer = text_measurer();
    if (measurer) {
        text_width = measurer(self->text_, self->text_size_).width;
    } else {
        text_width = static_cast<float>(self->text_.size()) *
                     self->text_size_ * 0.5f;
    }
    return {text_width, line_height};
}

void Component::layout(float width, float height) {
    YGNodeCalculateLayout(node_, width, height, YGDirectionLTR);
}

float Component::x() const {
    return YGNodeLayoutGetLeft(node_);
}

float Component::y() const {
    return YGNodeLayoutGetTop(node_);
}

float Component::width() const {
    return YGNodeLayoutGetWidth(node_);
}

float Component::height() const {
    return YGNodeLayoutGetHeight(node_);
}

void Component::set_absolute_position(float x, float y) {
    YGNodeStyleSetPositionType(node_, YGPositionTypeAbsolute);
    YGNodeStyleSetPosition(node_, YGEdgeLeft, x);
    YGNodeStyleSetPosition(node_, YGEdgeTop, y);
    dirty_ = true;
}

// D4p-1: the painted extent = the bounding box of the layout rect after the
// transform is applied around the layer's CENTER (the painter's center-pivot
// model). Each corner P maps to P' = center + M*(P - center), where M is the
// transform's linear part [a c; b d]; the extent is the min/max of the four
// mapped corners. Identity transform -> the layout bounds unchanged.
Rect Component::painted_bounds() const {
    const Rect bounds = Rect::make_xywh(x(), y(), width(), height());
    if (transform_.is_identity()) {
        return bounds;
    }
    const float cx = x() + width() * 0.5f;
    const float cy = y() + height() * 0.5f;
    const float xs[2] = {x(), bounds.right()};
    const float ys[2] = {y(), bounds.bottom()};
    float min_x = xs[0];
    float max_x = xs[0];
    float min_y = ys[0];
    float max_y = ys[0];
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 2; ++j) {
            const float dx = xs[i] - cx;
            const float dy = ys[j] - cy;
            // P' = center + M * (P - center); M is the linear part [a c; b d].
            const float px = cx + transform_.a() * dx + transform_.c() * dy;
            const float py = cy + transform_.b() * dx + transform_.d() * dy;
            if (px < min_x) min_x = px;
            if (px > max_x) max_x = px;
            if (py < min_y) min_y = py;
            if (py > max_y) max_y = py;
        }
    }
    return Rect::make_xywh(min_x, min_y, max_x - min_x, max_y - min_y);
}

// D5e-2: this component's accessibility snapshot — its ARIA semantics plus
// its children's, recursively, in DOCUMENT order (the add_child-at-the-end
// invariant). A VALUE copy: the bridge reads a consistent picture, and later
// tree mutations do not disturb a snapshot already taken.
AccessibleNode Component::accessible_node() const {
    AccessibleNode node;
    node.role = role_;
    node.label = label_;
    node.states = states_;
    node.children.reserve(children_.size());
    for (const auto& child : children_) {
        if (child) {
            node.children.push_back(child->accessible_node());
        }
    }
    return node;
}

} // namespace diesel