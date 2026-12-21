#include <diesel/app.hpp>

namespace diesel {

void App::run() {
    // D3a (headless): there is no window/GPU/scheduler to set up — they are
    // null stubs until D4 injects real ones. Just mount the view. Real setup +
    // event loop land in later rungs.
    mount_view();
}

} // namespace diesel