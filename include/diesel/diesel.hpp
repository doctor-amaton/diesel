#ifndef DIESEL_DIESEL_HPP
#define DIESEL_DIESEL_HPP

namespace diesel {

/// Library identity. This umbrella header grows into the full public surface
/// (App, Component, compositor, windowing) as the milestone ladder climbs.
inline constexpr int kAbiVersion = 1;

/// Human-readable library version. Defined in the library
/// (src/diesel/diesel.cpp), not inline, so the lib target owns a translation
/// unit from the very first commit.
const char* version();

} // namespace diesel

#endif // DIESEL_DIESEL_HPP