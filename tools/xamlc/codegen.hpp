// tools/xamlc/codegen.hpp
// ============================================================================
// D5f-2 — xamlc static C++ code generation: lower a VALIDATED XAML document
// into one readable C++20 header that builds a `diesel::Component` tree.
//
// The generated shape (one struct per document):
//
//   struct <PascalName> {
//       std::shared_ptr<diesel::Component> root;
//       std::shared_ptr<diesel::Component> <name>;  // every x:Name
//
//       static <PascalName> build() { ... }
//   };
//
// build() creates every node (document order), applies the element's lowered
// style/semantics setters, wires children with add_child (the append-at-END
// invariant — document order == visual order), and assigns every x:Name to a
// typed member. The story's .cpp calls build(), gets the nodes struct, and
// wires behavior imperatively (no reactive bindings — those are post-ladder
// MVVM).
//
// Codegen TRUSTS the schema validator: the CLI only invokes it on documents
// with zero diagnostics. Unknown elements/attributes are "can't happen" —
// defensively rejected here anyway (codegen is the last line of defense, not
// a replacement for the validator).
// ============================================================================

#ifndef XAMLC_CODEGEN_HPP
#define XAMLC_CODEGEN_HPP

#include "ast.hpp"

#include <stdexcept>
#include <string>

namespace xamlc {

/// Options controlling the generated header.
struct CodegenOptions {
    /// Source path recorded in the banner comment; also derives the struct
    /// name (PascalCase from the file name stem) and the include guard.
    std::string source_path;
};

/// Generate the C++20 header source for a validated document.
///
/// Throws std::runtime_error when the backend cannot lower the document
/// (diagnostics present, no root, unknown element, non-numeric style value,
/// malformed color). The CLI catches this and exits 1.
std::string generate(const Document& doc, const CodegenOptions& options);

}  // namespace xamlc

#endif  // XAMLC_CODEGEN_HPP