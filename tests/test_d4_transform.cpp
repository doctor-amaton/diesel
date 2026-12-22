// D4k-3 — the Transform type is diesel's OWN: the public component API must
// not leak a backend's matrix type (SkMatrix was the leak). This test pins the
// type's contract headlessly — no Skia, no compositor: identity by default,
// make_rotate's components, make_affine round-trip, is_identity.
//
// RED first: diesel/transform.hpp does not exist.
#include <diesel/transform.hpp>

#include <cmath>
#include <cstdio>

int main() {
    int failures = 0;

    // 1. Default-constructed is the identity.
    {
        diesel::Transform t;
        if (!t.is_identity()) {
            std::fprintf(stderr, "FAIL: default Transform is not identity\n");
            ++failures;
        }
    }

    // 2. make_rotate(45): [c -s; s c] — a=cos, b=sin, c=-sin, d=cos, e=f=0.
    {
        const float rad = 45.0f * 3.14159265358979323846f / 180.0f;
        const diesel::Transform t = diesel::Transform::make_rotate(45.0f);
        if (t.is_identity()) {
            std::fprintf(stderr, "FAIL: make_rotate(45) claims identity\n");
            ++failures;
        }
        const auto near = [](float got, float want) {
            return std::fabs(got - want) < 1e-5f;
        };
        if (!near(t.a(), std::cos(rad)) || !near(t.b(), std::sin(rad)) ||
            !near(t.c(), -std::sin(rad)) || !near(t.d(), std::cos(rad)) ||
            !near(t.e(), 0.0f) || !near(t.f(), 0.0f)) {
            std::fprintf(stderr,
                         "FAIL: make_rotate(45) components wrong "
                         "(a=%.4f b=%.4f c=%.4f d=%.4f)\n",
                         t.a(), t.b(), t.c(), t.d());
            ++failures;
        }
    }

    // 3. make_affine round-trips its six components.
    {
        const diesel::Transform t = diesel::Transform::make_affine(
            2.0f, 3.0f, 5.0f, 7.0f, 11.0f, 13.0f);
        if (t.a() != 2.0f || t.b() != 3.0f || t.c() != 5.0f ||
            t.d() != 7.0f || t.e() != 11.0f || t.f() != 13.0f) {
            std::fprintf(stderr, "FAIL: make_affine round-trip wrong\n");
            ++failures;
        }
    }

    // 4. make_rotate(0) IS the identity (cos 0 = 1, sin 0 = 0 exactly).
    {
        if (!diesel::Transform::make_rotate(0.0f).is_identity()) {
            std::fprintf(stderr, "FAIL: make_rotate(0) is not identity\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_transform: PASS (Transform is diesel's own: "
                    "identity default, rotate/affine components pinned, no "
                    "Skia in the type)\n");
    }
    return failures == 0 ? 0 : 1;
}