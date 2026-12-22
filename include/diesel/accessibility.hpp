#ifndef DIESEL_ACCESSIBILITY_HPP
#define DIESEL_ACCESSIBILITY_HPP

#include <map>
#include <string>
#include <vector>

namespace diesel {

// D5e-2: one node of the ACCESSIBILITY TREE — the backend-agnostic snapshot
// the platform bridge consumes (D5e-3: AT-SPI on Linux). It mirrors a
// Component's ARIA semantics (D5e-1) as a VALUE: `role` is the ARIA role
// spelling (empty = none), `label` is the accessible name, `states` are the
// ARIA-style named booleans (an unset state reads false — the lookup is
// total), and `children` follow DOCUMENT order (the same order the tree was
// built in — the add_child-at-the-end invariant).
//
// The seam law holds: no platform type crosses this header. The engine
// carries the MEANING; the bridge translates it into the platform's AT
// vocabulary (ARIA role -> AT-SPI role, named state -> AT-SPI state).
//
// HONEST SCOPE: no bounds/extents yet — they land when a test demands them
// (the AT-SPI Component interface needs them for screen-reader pointing),
// never before (no speculative fields).
struct AccessibleNode {
    std::string role;
    std::string label;
    std::map<std::string, bool> states;
    std::vector<AccessibleNode> children;

    // The total state lookup — an unset state reads false (the D5e-1
    // contract, mirrored on the snapshot).
    bool state(const std::string& name) const {
        auto it = states.find(name);
        return it != states.end() && it->second;
    }
};

} // namespace diesel

#endif // DIESEL_ACCESSIBILITY_HPP