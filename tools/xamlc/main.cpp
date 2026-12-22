// tools/xamlc/main.cpp
// ============================================================================
// D5f-2 — the xamlc CLI: XAML layout -> generated C++ header.
//
//   xamlc <input.xaml> <output.hpp>
//
// The total-parser law's last gate: a document with ANY diagnostic (parse or
// schema) exits 1 with `path:line:col: error: message` on stderr and writes
// NO output — generated files are never produced from bad input. A clean
// document lowers via codegen (which re-checks defensively) and writes the
// header; exit 0.
//
// The vcpm `custom` target (gen_xaml_fixtures) drives this per fixture:
//   cmd = ".build/bin/xamlc {{in}} {{out}}"
// ============================================================================

#include "codegen.hpp"
#include "parser.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: xamlc <input.xaml> <output.hpp>\n");
        return 1;
    }
    const std::string input = argv[1];
    const std::string output = argv[2];

    // --- read the source ----------------------------------------------------
    std::ifstream in(input, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "%s: error: cannot open input\n", input.c_str());
        return 1;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string source = ss.str();

    // --- parse + validate (the total frontend) ------------------------------
    const auto doc = xamlc::parse(source, input);
    if (!doc.diagnostics.empty()) {
        for (const auto& d : doc.diagnostics) {
            std::fprintf(stderr, "%s:%d:%d: error: %s\n", doc.source_path.c_str(),
                         d.loc.line, d.loc.column, d.message.c_str());
        }
        return 1;
    }

    // --- codegen (the last line of defense — throws on anything the schema
    //     let through) ----------------------------------------------------------
    std::string generated;
    try {
        generated = xamlc::generate(doc, xamlc::CodegenOptions{input});
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: error: %s\n", input.c_str(), e.what());
        return 1;
    }

    // --- write the header ------------------------------------------------------
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::fprintf(stderr, "%s: error: cannot write output\n", output.c_str());
        return 1;
    }
    out << generated;
    if (!out) {
        std::fprintf(stderr, "%s: error: failed writing output\n", output.c_str());
        return 1;
    }
    return 0;
}