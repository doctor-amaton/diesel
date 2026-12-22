#ifndef DIESEL_TRANSFORM_HPP
#define DIESEL_TRANSFORM_HPP

#include <cmath>

namespace diesel {

// A 2D affine transform for a layer — diesel's OWN, not a backend's. The
// public component API must not leak a backend's matrix type (SkMatrix was the
// leak); the compositor converts this to the backend's representation (SkMatrix
// today) at draw time, so one component tree serves every backend.
//
// Layout (column-vector convention, stored row-major):
//   [ a  c  e ]
//   [ b  d  f ]
//   [ 0  0  1 ]
// Default-constructed is the identity (no transform).
class Transform {
public:
    Transform() = default;

    /// The identity transform.
    static Transform identity() { return Transform(); }

    /// General 2D affine from its six components (see layout above).
    static Transform make_affine(float a, float b, float c, float d, float e,
                                 float f) {
        Transform t;
        t.m_[0] = a;
        t.m_[1] = b;
        t.m_[2] = c;
        t.m_[3] = d;
        t.m_[4] = e;
        t.m_[5] = f;
        return t;
    }

    /// Rotation by `degrees` around the origin (counterclockwise in math
    /// coordinates; the compositor pivots around the layer's center).
    static Transform make_rotate(float degrees) {
        const float rad = degrees * 3.14159265358979323846f / 180.0f;
        const float co = std::cos(rad);
        const float si = std::sin(rad);
        return make_affine(co, si, -si, co, 0.0f, 0.0f);
    }

    /// True when this is exactly the identity (default state, or rotate(0)).
    bool is_identity() const {
        return m_[0] == 1.0f && m_[1] == 0.0f && m_[2] == 0.0f &&
               m_[3] == 1.0f && m_[4] == 0.0f && m_[5] == 0.0f;
    }

    // Component accessors (see layout). The compositor's conversion reads
    // these; nothing else should need them.
    float a() const { return m_[0]; }
    float b() const { return m_[1]; }
    float c() const { return m_[2]; }
    float d() const { return m_[3]; }
    float e() const { return m_[4]; }
    float f() const { return m_[5]; }

private:
    // [ a c e ; b d f ; 0 0 1 ] — identity by default.
    float m_[6] = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
};

} // namespace diesel

#endif // DIESEL_TRANSFORM_HPP