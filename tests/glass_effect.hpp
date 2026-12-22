// tests/glass_effect.hpp
// ============================================================================
// THE canonical glass effect — the SINGLE source of truth for diesel's glass
// tests. test_d5j_glass validates the LOOK (gradient / depress / inner shadow /
// rounded corners); test_d5j_glass_shine validates the cursor tracking. Both
// include this header, so there is ONE diesel-side copy — no drift between the
// two tests (the hazard of hand-synced inline copies).
//
// carb's include/carb/glass.hpp carries an identical copy for production
// (carb::glass_button). carb cannot be included by diesel's tests, so the two
// are kept in sync BY HAND. Change one, change both.
//
// The engine binds (findUniform-guarded in skia_backend.cpp): u_ox/u_oy (layer
// origin), u_w/u_h (layer size), u_press (the press spring), u_time (the clock),
// and u_mx/u_my (the tracked pointer position, window space — D5j-5a).
// ============================================================================
#ifndef DIESEL_TESTS_GLASS_EFFECT_HPP
#define DIESEL_TESTS_GLASS_EFFECT_HPP

inline const char* kGlassEffect =
    "uniform float u_ox; uniform float u_oy; "
    "uniform float u_w;  uniform float u_h;  "
    "uniform float u_press;                          \n"
    "uniform float u_mx;  uniform float u_my;         \n"
    "vec4 main(vec2 inCoords) {                      \n"
    "  vec2 local = inCoords - vec2(u_ox, u_oy);     \n"
    "  float ly = local.y / max(u_h, 1.0);           \n"
    // glossy blue body: bright top -> deep blue bottom
    "  vec3 col = mix(vec3(0.55,0.70,0.90),          \n"
    "                 vec3(0.13,0.27,0.52), ly);     \n"
    // top shine: a bright band catching the light across the upper region
    "  col += vec3(smoothstep(0.5, 0.0, ly) * 0.35); \n"
    // depressed: the body darkens, and an inner shadow bites the edges
    "  col *= (1.0 - u_press * 0.20);                \n"
    "  float edge = min(min(local.x, u_w - local.x), \n"
    "                   min(local.y, u_h - local.y));\n"
    "  float inner = (1.0 - smoothstep(0.0, 5.0, edge)) * u_press;\n"
    "  col *= (1.0 - inner * 0.5);                   \n"
    // D5j-5b: ROUNDED CORNERS via a signed-distance field. The rounded-rect
    // SDF yields coverage 1 inside the shape, 0 outside, anti-aliased at the
    // edge; the color is premultiplied by coverage so the corners are truly
    // transparent (the root shows through), not a dark halo.
    "  float radius = 8.0;                           \n"
    "  vec2 halfSize = vec2(u_w, u_h) * 0.5;         \n"
    "  vec2 p = local - halfSize;                    \n"
    "  vec2 q = abs(p) - halfSize + radius;          \n"
    "  float sd = min(max(q.x, q.y), 0.0)            \n"
    "           + length(max(q, 0.0)) - radius;      \n"
    "  float cov = 1.0 - smoothstep(-1.0, 1.0, sd);  \n"
    // D5j-5b-2: the CURSOR-RELATIVE SHINE (Vista glass). The glow is centered on
    // the pointer's LOCAL position; hover ramps 1 -> 0 as the pointer moves from
    // inside the layer to 24px outside it — NEARBY-HOVER anticipation before the
    // cursor arrives, TRUE HOVER (full glow) once it is over. The glow is clipped
    // to the rounded shape by the premultiply below.
    "  vec2 p_ptr = vec2(u_mx, u_my) - vec2(u_ox, u_oy); \n"
    "  vec2 pc = p_ptr - halfSize;                       \n"
    "  vec2 qp = abs(pc) - halfSize + radius;            \n"
    "  float sd_ptr = min(max(qp.x, qp.y), 0.0)          \n"
    "             + length(max(qp, 0.0)) - radius;       \n"
    "  float hover = 1.0 - smoothstep(0.0, 24.0, sd_ptr);\n"
    "  float d = length(local - p_ptr);                  \n"
    "  float t = clamp(d / 24.0, 0.0, 1.0);              \n"
    "  float glow = hover * (1.0 - t * t);               \n"
    "  col += vec3(0.55, 0.70, 0.95) * glow * 0.5;       \n"
    "  return vec4(clamp(col, 0.0, 1.0) * cov, cov); \n"
    "}";

#endif  // DIESEL_TESTS_GLASS_EFFECT_HPP