// D4l-1 — the retained/damage rendering model needs a region type that is
// diesel's OWN, not a backend's: the damage region travels from the App
// (backend-agnostic) through the Backend seam (Skia-free) to the compositor
// (Skia). SkRect would leak Skia into the seam — the same law that made
// Transform diesel's own instead of SkMatrix. This test pins the Rect
// contract headlessly: empty default, xywh construction, intersection,
// union (the damage box is the UNION of dirty layers' rects).
//
// RED first: diesel/rect.hpp does not exist.
#include <diesel/rect.hpp>

#include <cstdio>

int main() {
    int failures = 0;
    using diesel::Rect;

    // 1. Default-constructed is empty.
    {
        Rect r;
        if (!r.is_empty()) {
            std::fprintf(stderr, "FAIL: default Rect is not empty\n");
            ++failures;
        }
    }

    // 2. make_xywh sets the components.
    {
        const Rect r = Rect::make_xywh(10.0f, 20.0f, 30.0f, 40.0f);
        if (r.x() != 10.0f || r.y() != 20.0f || r.width() != 30.0f ||
            r.height() != 40.0f) {
            std::fprintf(stderr,
                         "FAIL: make_xywh components wrong (%f,%f,%f,%f)\n",
                         r.x(), r.y(), r.width(), r.height());
            ++failures;
        }
        if (r.is_empty()) {
            std::fprintf(stderr, "FAIL: a 30x40 rect is not empty\n");
            ++failures;
        }
    }

    // 3. intersects: strict overlap is true; disjoint is false; edge-touching
    //    is false (a shared edge alone is not an overlap).
    {
        const Rect a = Rect::make_xywh(0.0f, 0.0f, 10.0f, 10.0f);
        const Rect overlap = Rect::make_xywh(5.0f, 5.0f, 10.0f, 10.0f);
        const Rect disjoint = Rect::make_xywh(20.0f, 20.0f, 10.0f, 10.0f);
        const Rect touching = Rect::make_xywh(10.0f, 0.0f, 10.0f, 10.0f);
        if (!a.intersects(overlap)) {
            std::fprintf(stderr, "FAIL: overlapping rects do not intersect\n");
            ++failures;
        }
        if (a.intersects(disjoint)) {
            std::fprintf(stderr, "FAIL: disjoint rects intersect\n");
            ++failures;
        }
        if (a.intersects(touching)) {
            std::fprintf(stderr,
                         "FAIL: edge-touching rects should not intersect "
                         "(strict overlap)\n");
            ++failures;
        }
        // intersects is symmetric.
        if (!overlap.intersects(a)) {
            std::fprintf(stderr, "FAIL: intersects is not symmetric\n");
            ++failures;
        }
    }

    // 4. united_with: the bounding box of both. Empty united with a rect is
    //    that rect (the damage box starts empty and grows). Two empties stay
    //    empty.
    {
        const Rect empty;
        const Rect a = Rect::make_xywh(0.0f, 0.0f, 10.0f, 10.0f);
        const Rect b = Rect::make_xywh(5.0f, 5.0f, 10.0f, 10.0f); // (5,5)-(15,15)

        const Rect e_plus_a = empty.united_with(a);
        if (e_plus_a.x() != 0.0f || e_plus_a.y() != 0.0f ||
            e_plus_a.width() != 10.0f || e_plus_a.height() != 10.0f) {
            std::fprintf(stderr,
                         "FAIL: empty united_with a should be a\n");
            ++failures;
        }

        const Rect ab = a.united_with(b);
        // bounding box of (0,0)-(10,10) and (5,5)-(15,15) = (0,0)-(15,15).
        if (ab.x() != 0.0f || ab.y() != 0.0f || ab.width() != 15.0f ||
            ab.height() != 15.0f) {
            std::fprintf(stderr,
                         "FAIL: union of a,b wrong (%f,%f,%f,%f) — expected "
                         "(0,0,15,15)\n",
                         ab.x(), ab.y(), ab.width(), ab.height());
            ++failures;
        }

        const Rect ee = empty.united_with(empty);
        if (!ee.is_empty()) {
            std::fprintf(stderr, "FAIL: empty united_with empty should be "
                                 "empty\n");
            ++failures;
        }
    }

    // 5. A zero-width/height rect is empty.
    {
        const Rect flat = Rect::make_xywh(0.0f, 0.0f, 0.0f, 10.0f);
        if (!flat.is_empty()) {
            std::fprintf(stderr,
                         "FAIL: a zero-width rect should be empty\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("test_d4_rect: PASS (Rect is diesel's own: empty default, "
                    "xywh, strict intersection, union grows the damage box — "
                    "no Skia in the type)\n");
    }
    return failures == 0 ? 0 : 1;
}