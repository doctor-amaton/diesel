// D0 — the bootstrap contract: vcpm builds the reborn diesel from scratch, the
// library links into the test binary, and the library identity resolves. If
// this test runs green, diesel has a working build from its very first commit.
//
// House pattern (inherited from the diesel-calc era): each test is a
// self-contained main() that returns 0 on success and nonzero on failure. vcpm's
// test script runs every .build/bin/test_* binary and fails the suite if any do.
#include <diesel/diesel.hpp>

#include <cstdio>
#include <cstring>

int main() {
    int failures = 0;

    if (std::strcmp(diesel::version(), "0.0.1") != 0) {
        std::fprintf(stderr, "FAIL: diesel::version() != \"0.0.1\" (got \"%s\")\n",
                     diesel::version());
        ++failures;
    }

    if (diesel::kAbiVersion != 1) {
        std::fprintf(stderr, "FAIL: diesel::kAbiVersion != 1 (got %d)\n",
                     diesel::kAbiVersion);
        ++failures;
    }

    if (failures == 0) {
        std::printf("test_d0_bootstrap: PASS (diesel %s, abi %d)\n",
                    diesel::version(), diesel::kAbiVersion);
    }
    return failures == 0 ? 0 : 1;
}