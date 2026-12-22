// D5f-1 — the xamlc FRONTEND: a total XML/XAML parser + schema validator,
// ported from legacy diesel-calc (the "total parsers only" invariant: never
// throws, recovers, reports every diagnostic in one pass). The frontend is
// backend-agnostic pure data + parsing — it does NOT depend on diesel; the
// codegen (D5f-2) is what targets diesel::Component.
//
// HEADLESS (no engine, no platform) — runs in CI.
//
// RED first: xamlc::parse does not exist in diesel's tree yet.
#include "../tools/xamlc/parser.hpp"

#include <cstdio>
#include <string>

namespace {

int failures = 0;

void check(bool cond, const char* what) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

bool has_diagnostic_containing(const xamlc::Document& doc,
                               const std::string& fragment) {
    for (const auto& d : doc.diagnostics) {
        if (d.message.find(fragment) != std::string::npos) {
            return true;
        }
    }
    return false;
}

}  // namespace

int main() {
    // A well-formed storybook layout parses cleanly: root + children + text.
    {
        const std::string xaml =
            "<Column width=\"100\" height=\"50\" gap=\"8\">\n"
            "  <Text text=\"Hello\" color=\"#FF0000\"/>\n"
            "  <Button x:Name=\"submit\" label=\"Submit\"/>\n"
            "</Column>\n";
        auto doc = xamlc::parse(xaml, "layout.xaml");
        check(doc.diagnostics.empty(), "well-formed layout must parse cleanly");
        check(doc.root.has_value(), "the root element must exist");
        if (doc.root.has_value()) {
            check(doc.root->name == "Column", "root must be <Column>");
            check(doc.root->children.size() == 2, "<Column> must have 2 children");
            if (doc.root->children.size() == 2) {
                check(doc.root->children[0].name == "Text", "first child is <Text>");
                check(doc.root->children[1].name == "Button", "second child is <Button>");
                check(doc.root->children[1].self_closed, "<Button/> is self-closed");
            }
        }
    }

    // Attributes carry their decoded values.
    {
        auto doc = xamlc::parse("<Column width=\"12.5\" gap=\"4\"/>");
        check(doc.diagnostics.empty(), "attribute layout parses cleanly");
        if (doc.root.has_value() && !doc.root->attributes.empty()) {
            check(doc.root->attributes[0].name == "width", "first attribute is width");
            check(doc.root->attributes[0].value == "12.5", "width value is 12.5");
        }
    }

    // Entity decoding in attribute values and text.
    {
        auto doc = xamlc::parse("<Text text=\"a &amp; b\"/>");
        check(doc.diagnostics.empty(), "entity attribute parses cleanly");
        if (doc.root.has_value() && !doc.root->attributes.empty()) {
            check(doc.root->attributes[0].value == "a & b",
                  "&amp; decodes to & in the attribute value");
        }
    }

    // An empty document: a diagnostic, never a crash.
    {
        auto doc = xamlc::parse("");
        check(has_diagnostic_containing(doc, "root element"),
              "an empty document reports 'expected a root element'");
    }

    // Malformed structures each yield a diagnostic (and parsing RECOVERS —
    // the total-parser contract: never throws, keeps going).
    {
        auto doc = xamlc::parse("<Column><Text></Column>");  // mismatched closer
        check(has_diagnostic_containing(doc, "mismatched closing tag"),
              "a mismatched closing tag is diagnosed");
    }
    {
        auto doc = xamlc::parse("<Column>");  // unclosed tag
        check(has_diagnostic_containing(doc, "unclosed tag"),
              "an unclosed tag is diagnosed");
    }
    {
        auto doc = xamlc::parse("<Bogus/>");  // unknown element
        check(has_diagnostic_containing(doc, "unknown element"),
              "an unknown element is diagnosed");
    }
    {
        auto doc = xamlc::parse("<Column bogus=\"1\"/>");  // unknown attribute
        check(has_diagnostic_containing(doc, "unknown attribute"),
              "an unknown attribute is diagnosed");
    }
    {
        auto doc = xamlc::parse("<Button x:Name=\"9lives\" label=\"x\"/>");
        check(has_diagnostic_containing(doc, "invalid x:Name"),
              "a non-identifier x:Name is diagnosed");
    }
    {
        auto doc = xamlc::parse("<Button x:Name=\"a\"/><Button x:Name=\"a\"/>");
        // two roots -> the second is "after the root closed"; the duplicate
        // x:Name check needs a single root, so check the structural error:
        check(!doc.diagnostics.empty(), "a second root element is diagnosed");
    }
    {
        auto doc = xamlc::parse("<Column width=\"abc\"/>");  // bad float
        check(has_diagnostic_containing(doc, "not a valid number"),
              "a non-numeric width is diagnosed");
    }
    {
        auto doc = xamlc::parse("<Text color=\"red\"/>");  // bad hex
        check(has_diagnostic_containing(doc, "expected #RRGGBB"),
              "a non-hex color is diagnosed");
    }

    // TOTALITY: garbage input never throws and never crashes — it returns
    // with diagnostics (the inherited total-parser law).
    {
        const std::string garbage = "<><<<>>>%%%<<<Column width=>>>\0\xFF\xFE";
        auto doc = xamlc::parse(garbage, "garbage.xaml");  // must not throw/crash
        check(true, "garbage input is handled without throwing or crashing");
    }
    {
        // Deeply nested + unclosed: recovery must terminate (no infinite loop).
        std::string deep;
        for (int i = 0; i < 200; ++i) deep += "<Box>";
        auto doc = xamlc::parse(deep);  // 200 unclosed <Box>
        check(!doc.diagnostics.empty(), "200 unclosed tags are diagnosed, not looped");
    }

    if (failures == 0) {
        std::printf("test_d5f_frontend: PASS (the xamlc frontend is total — "
                    "well-formed XAML parses to a clean AST, malformed XAML "
                    "yields precise diagnostics and RECOVERS, garbage never "
                    "throws or loops)\n");
    }
    return failures == 0 ? 0 : 1;
}