// tools/xamlc/parser.hpp
// ============================================================================
// D5f — xamlc recursive-descent parser + static schema validator, ported from
// legacy diesel-calc's xamlc (the M13 frontend).
//
// Pipeline: lex() -> Parser::run() (well-formedness) -> validate() (schema).
// The parser is deliberately PERMISSIVE about recovering from malformed input
// (every error is recorded, parsing continues) so a single bad file yields
// every diagnostic in one pass — exactly what a compiler should do (the
// inherited "total parsers only" invariant: never throws, recovers, reports
// `path:line:col: error:`).
//
// PORT NOTES (vs legacy):
//   - The binding parser ({x:Bind} markup) is DROPPED — reactive bindings are
//     post-ladder MVVM (ARCHITECTURE.md). D5f generates a STATIC component
//     tree; behavior (clicks, keys, IME) is wired imperatively in the story's
//     .cpp via x:Name handles. OnClick/Hover/Tint/Shader validation goes with
//     them.
//   - default_schema() is the NEW engine dialect (Column/Row/Box/Text/Button),
//     not legacy diesel-calc's (GlassButton/Button3DS are gone).
//   - Value contracts: numeric layout attributes must be float literals;
//     color must be a #RRGGBB/#AARRGGBB hex literal — bad values are parse
//     diagnostics, never silent fallbacks (schema-driven validation).
// ============================================================================

#ifndef XAMLC_PARSER_HPP
#define XAMLC_PARSER_HPP

#include "ast.hpp"
#include "lexer.hpp"

#include <string>
#include <utility>
#include <vector>

namespace xamlc {

/// Static schema: which tags exist and which attributes they accept.
/// Extensible (custom user controls register here).
struct Schema {
    std::vector<std::pair<std::string, std::vector<std::string>>> elements;
    std::vector<std::string> common_attributes;     ///< allowed on every element
    std::vector<std::string> root_only_attributes;  ///< allowed on root only
};

namespace detail {

/// Recursive-descent parser over the token stream. Never throws; records
/// every diagnostic and keeps going.
class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {
        if (tokens_.empty()) {
            tokens_.push_back(Token{});  // exactly one Eof
        }
    }

    const std::vector<Diagnostic>& diagnostics() const { return diagnostics_; }

    /// Parse the whole document; returns the root element (or nullopt when
    /// the document is empty / has no well-formed root).
    std::optional<ElementNode> run() {
        std::optional<ElementNode> root;
        for (;;) {
            skip_ignorable();
            const Token& t = peek();
            if (t.kind == TokenKind::Eof) {
                break;
            }
            if (t.kind == TokenKind::Text) {
                if (!detail::is_whitespace_only(t.value)) {
                    error_(t, "unexpected text outside of the root element");
                }
                advance();
                continue;
            }
            if (t.kind == TokenKind::Open) {
                if (root.has_value()) {
                    error_(t, "unexpected element after the root element has closed");
                    while (peek().kind != TokenKind::Eof) advance();
                    break;
                }
                root = parse_element();
                continue;
            }
            // Stray structural token at document level.
            error_(t, "unexpected token at document level");
            advance();
        }
        if (!root.has_value()) {
            error_(peek(), "expected a root element");
        }
        return root;
    }

private:
    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
    std::vector<Diagnostic> diagnostics_;

    const Token& peek() const { return tokens_[pos_]; }

    const Token& peek(std::size_t n) const {
        return tokens_[std::min(pos_ + n, tokens_.size() - 1)];
    }

    void advance() {
        if (pos_ + 1 < tokens_.size()) {
            ++pos_;
        }
    }

    void skip_ignorable() {
        while (peek().kind == TokenKind::Comment || peek().kind == TokenKind::PI) {
            advance();
        }
    }

    void error_(const Token& t, std::string message) {
        diagnostics_.push_back(Diagnostic{t.loc, std::move(message)});
    }

    void error_(SourceLocation loc, std::string message) {
        diagnostics_.push_back(Diagnostic{loc, std::move(message)});
    }

    /// Consume tokens until the next '>' (or EOF) — used to recover from a
    /// broken start tag without cascading into infinite loops.
    void skip_to_tag_end() {
        while (peek().kind != TokenKind::Close && peek().kind != TokenKind::Eof) {
            advance();
        }
        if (peek().kind == TokenKind::Close) {
            advance();
        }
    }

    std::optional<ElementNode> parse_element() {
        // Current token is the opening '<'.
        ElementNode node;
        node.loc = peek().loc;
        advance();

        if (peek().kind == TokenKind::Slash) {
            error_(peek(), "unexpected closing tag — expected an element name");
            skip_to_tag_end();
            return std::nullopt;
        }
        if (peek().kind != TokenKind::Name) {
            error_(peek(), "expected an element name after '<'");
            skip_to_tag_end();
            return std::nullopt;
        }
        node.name = peek().name;
        advance();

        // --- attributes -------------------------------------------------------
        std::vector<std::string> seen_attributes;
        for (;;) {
            skip_ignorable();
            const Token& t = peek();
            if (t.kind == TokenKind::Name) {
                Attribute attr;
                attr.name = t.name;
                attr.loc = t.loc;
                advance();
                if (peek().kind == TokenKind::Assign) {
                    advance();
                    if (peek().kind == TokenKind::String) {
                        attr.value = peek().value;
                        advance();
                    } else {
                        error_(peek(), "attribute '" + attr.name +
                                           "' requires a quoted value");
                    }
                } else {
                    error_(t, "attribute '" + attr.name + "' is missing a value");
                }
                if (detail::contains(seen_attributes, attr.name)) {
                    error_(t, "duplicate attribute '" + attr.name + "'");
                }
                seen_attributes.push_back(attr.name);
                node.attributes.push_back(std::move(attr));
                continue;
            }
            if (t.kind == TokenKind::Slash) {
                advance();
                if (peek().kind == TokenKind::Close) {
                    node.end_loc = peek().loc;
                    node.self_closed = true;
                    advance();
                    return node;
                }
                error_(peek(), "expected '>' to close the start tag");
                skip_to_tag_end();
                return node;
            }
            if (t.kind == TokenKind::Close) {
                node.end_loc = peek().loc;
                advance();
                break;  // start tag complete; descend into children
            }
            if (t.kind == TokenKind::Open) {
                error_(t, "unexpected '<' inside a start tag");
                advance();
                continue;
            }
            if (t.kind == TokenKind::Eof) {
                error_(node.loc, "unclosed tag '" + node.name + "'");
                return node;
            }
            // Stray token inside a start tag.
            error_(t, "unexpected token inside a start tag");
            advance();
        }

        parse_children(node);
        return node;
    }

    void parse_children(ElementNode& node) {
        std::string text_accumulator;
        for (;;) {
            skip_ignorable();
            const Token& t = peek();

            if (t.kind == TokenKind::Open) {
                // Potential end tag: Open Slash Name Close.
                if (peek(1).kind == TokenKind::Slash &&
                    peek(2).kind == TokenKind::Name) {
                    if (peek(2).name == node.name) {
                        // Matching closer: consume Open Slash Name [Close].
                        const std::size_t closers =
                            (peek(3).kind == TokenKind::Close) ? 4 : 3;
                        for (std::size_t k = 0; k < closers; ++k) advance();
                        node.text = detail::trim(text_accumulator);
                        return;
                    }
                    error_(t, "mismatched closing tag '</" + peek(2).name +
                                  ">' (expected '</" + node.name + ">)");
                    const std::size_t skip =
                        (peek(3).kind == TokenKind::Close) ? 4 : 3;
                    for (std::size_t k = 0; k < skip; ++k) advance();
                    continue;
                }
                auto child = parse_element();
                if (child.has_value()) {
                    node.children.push_back(std::move(*child));
                }
                continue;
            }
            if (t.kind == TokenKind::Text) {
                text_accumulator += t.value;
                advance();
                continue;
            }
            if (t.kind == TokenKind::Eof) {
                error_(node.loc, "unclosed tag '" + node.name + "'");
                node.text = detail::trim(text_accumulator);
                return;
            }
            // Stray token at content level.
            error_(t, "unexpected token in element content");
            advance();
        }
    }
};

}  // namespace detail

/// The built-in component schema: the NEW engine's storybook dialect.
/// Column/Row are flex containers (the element NAME encodes the direction);
/// Box is a generic container; Text is a label; Button is a click source whose
/// behavior is wired in the story's .cpp (no OnClick here — bindings are
/// post-ladder). Layout attributes are width/height/flex_grow (+ gap on the
/// containers).
inline Schema default_schema() {
    Schema schema;
    // D5f-2: containers carry `color` (the fixture demands it — a Box with no
    // fill is invisible; TDD law: the test demanded the field first).
    schema.elements.emplace_back(
        "Column",
        std::vector<std::string>{"width", "height", "flex_grow", "gap", "color"});
    schema.elements.emplace_back(
        "Row",
        std::vector<std::string>{"width", "height", "flex_grow", "gap", "color"});
    schema.elements.emplace_back(
        "Box", std::vector<std::string>{"width", "height", "flex_grow", "color"});
    schema.elements.emplace_back(
        "Text", std::vector<std::string>{"text", "color"});
    schema.elements.emplace_back(
        "Button", std::vector<std::string>{"label"});
    schema.common_attributes = {"x:Name"};
    return schema;
}

namespace detail {

/// Attributes whose value must be a float literal (the layout surface).
inline bool is_numeric_attribute(const std::string& name) {
    return name == "width" || name == "height" || name == "flex_grow" ||
           name == "gap";
}

inline void validate_element(
    const ElementNode& node,
    bool is_root,
    const Schema& schema,
    std::vector<Diagnostic>& out,
    std::vector<std::pair<std::string, SourceLocation>>& declared_names) {

    const std::vector<std::string>* allowed = nullptr;
    for (const auto& entry : schema.elements) {
        if (entry.first == node.name) {
            allowed = &entry.second;
            break;
        }
    }

    if (allowed == nullptr) {
        out.push_back(Diagnostic{node.loc, "unknown element '" + node.name + "'"});
    } else {
        for (const Attribute& attr : node.attributes) {
            const bool known =
                detail::contains(*allowed, attr.name) ||
                detail::contains(schema.common_attributes, attr.name) ||
                (is_root && detail::contains(schema.root_only_attributes, attr.name));
            if (!known) {
                out.push_back(Diagnostic{
                    attr.loc,
                    "unknown attribute '" + attr.name + "' on element '" + node.name + "'"});
            }
            if (attr.name == "x:Name") {
                if (attr.value.empty()) {
                    out.push_back(
                        Diagnostic{attr.loc, "x:Name must not be empty"});
                } else if (!is_valid_identifier(attr.value)) {
                    out.push_back(Diagnostic{
                        attr.loc,
                        "invalid x:Name identifier '" + attr.value + "'"});
                }
                for (const auto& declared : declared_names) {
                    if (declared.first == attr.value) {
                        out.push_back(Diagnostic{
                            attr.loc,
                            "duplicate x:Name '" + attr.value +
                                "' (already declared at line " +
                                std::to_string(declared.second.line) + ")"});
                        break;
                    }
                }
                declared_names.emplace_back(attr.value, attr.loc);
            }
            // Value contracts: bad values are parse diagnostics, never silent
            // fallbacks (schema-driven validation, not a codegen mystery).
            if (is_numeric_attribute(attr.name) &&
                !is_valid_float_literal(attr.value)) {
                out.push_back(Diagnostic{
                    attr.loc,
                    "attribute '" + attr.name + "' value '" + attr.value +
                        "' is not a valid number"});
            }
            if (attr.name == "color" && !is_hex_color_literal(attr.value)) {
                out.push_back(Diagnostic{
                    attr.loc,
                    "malformed color '" + attr.value +
                        "'; expected #RRGGBB or #AARRGGBB"});
            }
        }
    }

    for (const ElementNode& child : node.children) {
        validate_element(child, false, schema, out, declared_names);
    }
}

}  // namespace detail

/// Schema-validate a parsed document: unknown elements/attributes, duplicate
/// x:Name identifiers, invalid identifiers, bad numeric/color values.
inline std::vector<Diagnostic> validate(const Document& doc,
                                        const Schema& schema = default_schema()) {
    std::vector<Diagnostic> out;
    std::vector<std::pair<std::string, SourceLocation>> declared_names;
    if (doc.root.has_value()) {
        detail::validate_element(*doc.root, true, schema, out, declared_names);
    }
    return out;
}

/// Full frontend pipeline: lex, parse, schema-validate. The schema is
/// injectable — a custom-control registration extends it, so custom elements
/// validate exactly like built-ins.
inline Document parse(const std::string& source,
                      const std::string& source_path = "<input>",
                      const Schema& schema = default_schema()) {
    Document doc;
    doc.source_path = source_path;

    detail::Parser parser(lex(source));
    doc.root = parser.run();
    for (const Diagnostic& d : parser.diagnostics()) {
        doc.diagnostics.push_back(d);
    }
    if (doc.root.has_value()) {
        for (const Diagnostic& d : validate(doc, schema)) {
            doc.diagnostics.push_back(d);
        }
    }
    return doc;
}

}  // namespace xamlc

#endif  // XAMLC_PARSER_HPP