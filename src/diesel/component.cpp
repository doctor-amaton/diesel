#include <diesel/component.hpp>

namespace diesel {

Component::Component() : node_(YGNodeNew()) {}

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

} // namespace diesel