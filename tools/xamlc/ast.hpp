// tools/xamlc/ast.hpp
// ============================================================================
// D5f — xamlc abstract syntax tree, ported from legacy diesel-calc's xamlc
// (the M13 frontend). Pure data: source locations, attributes, element nodes,
// diagnostics, and the parsed document. Zero dependencies beyond the standard
// library — this header is shared by the lexer, the parser, the schema
// validator, the codegen, the CLI, and the unit tests.
//
// PORT NOTE: identical in shape to the legacy AST (it was already backend-
// agnostic pure data). The namespace is `xamlc` (the tool's own — it does not
// belong to the diesel engine; the engine never names XAML).
// ============================================================================

#ifndef XAMLC_AST_HPP
#define XAMLC_AST_HPP

#include <optional>
#include <string>
#include <vector>

namespace xamlc {

/// 1-based line/column source location (columns count characters, not bytes —
/// the lexer normalizes multi-byte UTF-8 to a single column step).
struct SourceLocation {
    int line = 1;
    int column = 1;
};

/// A single attribute inside a start tag: name, decoded value, and the
/// location of the attribute *name* (for precise diagnostics).
struct Attribute {
    std::string name;
    std::string value;
    SourceLocation loc;
};

/// An XML/XAML element: <name attr="value">children</name>.
struct ElementNode {
    std::string name;          ///< Tag name, e.g. "Column" or "x:Foo".
    SourceLocation loc;        ///< Location of the opening '<'.
    SourceLocation end_loc;    ///< Location of the '>' that terminates
                               ///< the start tag ('/>' for self-closed).
    std::vector<Attribute> attributes;
    std::vector<ElementNode> children;
    std::string text;          ///< Trimmed character data, if any.
    bool self_closed = false;  ///< True when written as <name />.
};

/// A validator/parser diagnostic. The CLI renders these as
/// `path:line:col: error: message` on stderr.
struct Diagnostic {
    SourceLocation loc;
    std::string message;
};

/// A parsed XAML document: optional root element plus every diagnostic
/// produced while lexing, parsing, and schema-validating.
struct Document {
    std::optional<ElementNode> root;
    std::vector<Diagnostic> diagnostics;
    std::string source_path;
};

}  // namespace xamlc

#endif  // XAMLC_AST_HPP