#ifndef DIESEL_RECT_HPP
#define DIESEL_RECT_HPP

namespace diesel {

// An axis-aligned rectangle — diesel's OWN, not a backend's. The retained/
// damage rendering model carries a damage REGION from the App (backend-
// agnostic) through the Backend seam (Skia-free) to the compositor (Skia);
// SkRect would leak Skia into that seam, exactly as SkMatrix would have. The
// compositor converts this to its own rect at draw time.
//
// A default-constructed Rect is EMPTY (zero area). `united_with` grows a
// damage box: empty united with a rect is that rect, so a box can start empty
// and accumulate the union of dirty layers.
class Rect {
public:
    Rect() = default;

    /// A rect at (x, y) with the given size.
    static Rect make_xywh(float x, float y, float width, float height) {
        Rect r;
        r.x_ = x;
        r.y_ = y;
        r.w_ = width;
        r.h_ = height;
        return r;
    }

    float x() const { return x_; }
    float y() const { return y_; }
    float width() const { return w_; }
    float height() const { return h_; }
    float right() const { return x_ + w_; }
    float bottom() const { return y_ + h_; }

    /// True when the rect has no area (default state, or a zero side).
    bool is_empty() const { return w_ <= 0.0f || h_ <= 0.0f; }

    /// The rect shifted by (dx, dy), size unchanged. D4p-2: the damage model
    /// carries PARENT-relative rects (a Component's painted_bounds is relative
    /// to its parent) and translates them into WINDOW space by the accumulated
    /// ancestor offset; this is that translation, spelled once.
    Rect translated_by(float dx, float dy) const {
        return make_xywh(x_ + dx, y_ + dy, w_, h_);
    }

    /// STRICT overlap: edge-touching alone is NOT an intersection.
    bool intersects(const Rect& other) const {
        return x_ < other.right() && other.x() < right() &&
               y_ < other.bottom() && other.y() < bottom();
    }

    /// The bounding box of both rects. An empty operand is a no-op, so a
    /// damage box can start empty and grow: empty.united_with(a) == a.
    Rect united_with(const Rect& other) const {
        if (is_empty()) {
            return other;
        }
        if (other.is_empty()) {
            return *this;
        }
        const float left = x_ < other.x_ ? x_ : other.x_;
        const float top = y_ < other.y_ ? y_ : other.y_;
        const float r = right() > other.right() ? right() : other.right();
        const float b = bottom() > other.bottom() ? bottom() : other.bottom();
        return make_xywh(left, top, r - left, b - top);
    }

private:
    float x_ = 0.0f;
    float y_ = 0.0f;
    float w_ = 0.0f;
    float h_ = 0.0f;
};

} // namespace diesel

#endif // DIESEL_RECT_HPP