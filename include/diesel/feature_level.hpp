#ifndef DIESEL_FEATURE_LEVEL_HPP
#define DIESEL_FEATURE_LEVEL_HPP

namespace diesel {

// diesel's rendering feature tiers, ordered ascending. A backend declares the
// highest tier it can serve (feature_level()); consumers ask supports() before
// they use a feature — that is the feature-level exposition. Skia's runtime
// SKSL is the CEILING (kRuntimeShader), not the only path: the engine must not
// marry any one backend, and the tiers say what each may serve.
//
// Tiers (ascending capability):
//   kFlatFill      — flat color fills, z-order compositing
//   kTransform     — + 2D/3D-affine layer transforms
//   kShader        — + baked/static shader effects
//   kRuntimeShader — + runtime-compiled shader effects (Skia SKSL = ceiling)
enum class FeatureLevel {
    kFlatFill = 0,
    kTransform = 1,
    kShader = 2,
    kRuntimeShader = 3,
};

} // namespace diesel

#endif // DIESEL_FEATURE_LEVEL_HPP