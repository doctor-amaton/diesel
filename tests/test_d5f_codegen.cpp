// D5f-2 — the xamlc CODEGEN: a validated XAML document lowers to a C++ header
// that builds a diesel::Component tree. End-to-end contract:
//
//   1. The build pipeline runs the xamlc CLI on tests/fixtures/*.xaml (a vcpm
//      custom target) BEFORE this TU compiles — the generated header
//      "simple_view.xaml.hpp" is a build product, never hand-edited.
//   2. The generated struct exposes every x:Name as a typed member; build()
//      returns the nodes struct (root + named handles).
//   3. The lowering is SEMANTIC, not textual: the test asserts the BUILT TREE
//      (direction, gap, color, text, role, focusability) and the LAYOUT
//      GEOMETRY (gap visible in computed child positions — the whole
//      codegen -> Component -> Yoga chain in one assertion).
//   4. The CLI refuses documents with diagnostics (exit 1 + precise stderr),
//      the total-parser law's last gate before codegen.
//
// HEADLESS (no window, no GPU) — runs in CI.
#include "simple_view.xaml.hpp"

#include <diesel/component.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace {

int failures = 0;

void check(bool cond, const char* what) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

bool nearly(float a, float b) {
    return std::fabs(a - b) < 0.001f;
}

/// Locate the xamlc binary the build just produced. `vcpm test` runs each
/// test with CWD = project root, so the relative candidate path is the
/// portable way (same trick legacy xamlc's CLI tests used).
std::string find_xamlc() {
    static const char* const kCandidates[] = {
        ".build/bin/xamlc",
        "./xamlc",
    };
    for (const char* candidate : kCandidates) {
        std::FILE* f = std::fopen(candidate, "rb");
        if (f != nullptr) {
            std::fclose(f);
            return candidate;
        }
    }
    return {};
}

int run(const std::string& cmd) {
    return std::system(cmd.c_str());
}

}  // namespace

int main() {
    // --- 1. The generated tree builds ---------------------------------------
    auto view = SimpleView::build();
    check(view.root != nullptr, "build() returns a root component");
    if (!view.root) {
        std::fprintf(stderr, "test_d5f_codegen: FAIL (no root)\n");
        return 1;
    }

    // --- 2. The root's declared style landed on the Component ---------------
    check(view.root->direction() == YGFlexDirectionColumn,
          "<Column> lowers to flex direction column");
    check(nearly(view.root->gap(), 8.0f), "gap=\"8\" lowers to set_gap(8)");
    check(view.root->color() == 0xFF202020u,
          "color=\"#202020\" lowers to set_color(0xFF202020)");

    // --- 3. Children in document order, each lowered correctly --------------
    const auto& kids = view.root->children();
    check(kids.size() == 3, "<Column> has 3 children in document order");
    if (kids.size() == 3) {
        // <Text text="Hello" color="#FF0000"/>
        check(kids[0]->text() == "Hello", "<Text> lowers its text attribute");
        check(kids[0]->text_color() == 0xFFFF0000u,
              "<Text> color lowers to set_text_color");
        // <Button x:Name="submit" label="Submit"/>
        check(kids[1]->text() == "Submit",
              "<Button> lowers its label attribute to text");
        check(kids[1]->is_focusable(), "<Button> is focusable");
        check(kids[1]->role() == "button", "<Button> carries ARIA role 'button'");
        check(view.submit == kids[1],
              "x:Name=\"submit\" handle points at the Button node");
        // <Box width="50" height="50" color="#00FF00"/>
        check(kids[2]->color() == 0xFF00FF00u,
              "<Box> color lowers to set_color");
    }

    // --- 4. The LAYOUT proves the whole chain --------------------------------
    // Column, gap 8: the auto-sized children stack vertically with the gap
    // between them; the Box keeps its declared 50x50. If direction/gap/color
    // had not reached Yoga, these positions would differ.
    view.root->layout(200.0f, 100.0f);
    check(nearly(view.root->width(), 200.0f), "root width 200 after layout");
    check(nearly(view.root->height(), 100.0f), "root height 100 after layout");
    if (kids.size() == 3) {
        check(nearly(kids[0]->y(), 0.0f), "first child at y=0");
        check(nearly(kids[1]->y(), 8.0f),
              "second child at y=8 (gap between auto-sized children)");
        check(nearly(kids[2]->y(), 16.0f),
              "third child at y=16 (gap x2)");
        check(nearly(kids[2]->width(), 50.0f), "Box width 50 after layout");
        check(nearly(kids[2]->height(), 50.0f), "Box height 50 after layout");
    }

    // --- 5. The CLI contract: valid in -> exit 0; diagnostics -> exit 1 -----
    const std::string xamlc = find_xamlc();
    if (xamlc.empty()) {
        std::fprintf(stderr,
                     "FAIL: xamlc binary not found (run via vcpm test from the "
                     "project root)\n");
        ++failures;
    } else {
        // A valid document generates a header (exit 0, output written).
        const int ok = run(xamlc + " tests/fixtures/simple_view.xaml "
                              "/tmp/opencode/d5f_cli_ok.hpp");
        check(ok == 0, "xamlc exits 0 on a valid document");
        std::FILE* f = std::fopen("/tmp/opencode/d5f_cli_ok.hpp", "rb");
        check(f != nullptr, "xamlc wrote the output header");
        if (f != nullptr) {
            std::fclose(f);
            std::remove("/tmp/opencode/d5f_cli_ok.hpp");
        }
        // A document with diagnostics refuses to generate (exit 1).
        {
            std::ofstream bad("/tmp/opencode/d5f_cli_bad.xaml");
            bad << "<Column bogus=\"1\"/>\n";
        }
        const int refused = run(xamlc + " /tmp/opencode/d5f_cli_bad.xaml "
                                    "/tmp/opencode/d5f_cli_bad.hpp");
        check(refused != 0, "xamlc exits nonzero when the document has diagnostics");
        std::FILE* bad_out = std::fopen("/tmp/opencode/d5f_cli_bad.hpp", "rb");
        check(bad_out == nullptr,
              "xamlc does NOT write an output header for a bad document");
        if (bad_out != nullptr) {
            std::fclose(bad_out);
            std::remove("/tmp/opencode/d5f_cli_bad.hpp");
        }
        std::remove("/tmp/opencode/d5f_cli_bad.xaml");
    }

    if (failures == 0) {
        std::printf("test_d5f_codegen: PASS (the XAML lowered to a real Component "
                    "tree — direction/gap/color/text/role/focus landed, x:Name "
                    "handles point at the right nodes, the gap is visible in the "
                    "computed layout, and the CLI refuses bad documents)\n");
    }
    return failures == 0 ? 0 : 1;
}