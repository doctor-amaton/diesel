#ifndef DIESEL_COMPONENT_HPP
#define DIESEL_COMPONENT_HPP

#include <yoga/Yoga.h>

#include <memory>
#include <vector>

namespace diesel {

// A node in diesel's UI tree. Owns one Yoga node for layout; children are held
// by shared_ptr and mirrored onto the Yoga tree in document order (append at
// the END — visual order must match declaration order).
//
// D1 scope: layout only. Painting, events, and the reactive system land in
// later rungs; this class deliberately stays minimal until a failing test
// demands more.
class Component : public std::enable_shared_from_this<Component> {
public:
    Component();
    ~Component();

    Component(const Component&) = delete;
    Component& operator=(const Component&) = delete;

    /// Append `child` to this component's children (document order == visual
    /// order). No-op if `child` is null.
    void add_child(std::shared_ptr<Component> child);

    // Minimal style setters (D1). More arrive with the compositor.
    void set_width(float width);
    void set_height(float height);
    void set_flex_grow(float grow);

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

    /// Escape hatch to the underlying Yoga node (for the compositor and
    /// advanced layout). Encapsulation may tighten in a later rung.
    YGNodeRef yoga_node() const { return node_; }

private:
    YGNodeRef node_;
    std::vector<std::shared_ptr<Component>> children_;
    std::weak_ptr<Component> parent_;
};

} // namespace diesel

#endif // DIESEL_COMPONENT_HPP