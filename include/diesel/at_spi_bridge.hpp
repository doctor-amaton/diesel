#ifndef DIESEL_AT_SPI_BRIDGE_HPP
#define DIESEL_AT_SPI_BRIDGE_HPP

#include <diesel/component.hpp>

#include <string>

namespace diesel {

// D5e-3: the AT-SPI bridge — exposes a component tree's ARIA semantics
// (D5e-1/D5e-2) to the Linux accessibility bus (AT-SPI2) over raw D-Bus.
// Screen readers (Orca, ...) find the tree under the desktop through the
// org.a11y.atspi.Socket.Embed handshake. LINUX-ONLY by nature: the engine
// carries the MEANING (the component's role/label/states); the bridge
// TRANSLATES it into the platform's AT vocabulary (ARIA role -> AT-SPI role,
// named state -> AT-SPI state bit). Other platforms get their own bridge
// behind the same idea — the engine never names AT-SPI.
//
// All D-Bus state hides behind the pimpl (the WaylandWindow pattern) so this
// header stays free of dbus includes.
class AtSpiBridge {
public:
    AtSpiBridge();
    ~AtSpiBridge();

    AtSpiBridge(const AtSpiBridge&) = delete;
    AtSpiBridge& operator=(const AtSpiBridge&) = delete;

    // Connect to the a11y bus, expose `root`'s accessibility tree (one D-Bus
    // object per node, wrapped in an APPLICATION-role root named app_name),
    // and register with the registry via Socket.Embed. Returns false when the
    // a11y bus is unreachable or the protocol is missing — honest failure,
    // never a crash (the caller skips or degrades; the engine keeps rendering).
    //
    // HONEST SCOPE: the tree is snapshotted at start() — later mutations of
    // the component tree are not reflected until the next start() (live
    // re-registration is a later refinement). Extents/pointing are absent
    // (the Component interface is not implemented — GetInterfaces says so
    // honestly rather than lying with zeros).
    bool start(Component& root, const std::string& app_name);

    // Serve pending D-Bus method calls (screen readers query asynchronously);
    // timeout_ms bounds the wait (0 = non-blocking poll). The app's event
    // loop calls this each iteration.
    void dispatch(int timeout_ms);

    // Unregister (Socket.Unembed) and disconnect. Idempotent.
    void stop();

    // The bridge's D-Bus name on the a11y bus + the path of its APPLICATION
    // root object — the coordinates a consumer needs to walk into the tree
    // (diagnostics, like input_bound()). Empty before start().
    const std::string& bus_name() const;
    const std::string& app_root_path() const;

private:
    struct Impl;
    Impl* impl_;
};

} // namespace diesel

#endif // DIESEL_AT_SPI_BRIDGE_HPP