// tools/xamlc/codegen.cpp
// ============================================================================
// D5f-2 — xamlc static C++ code generation (the implementation).
//
// Lowers a *validated* xamlc::Document into one readable C++20 header. The
// element lowering table is the source of truth for WHAT each tag means:
//
//   Column  -> set_direction(YGFlexDirectionColumn)   (the tag NAME encodes
//   Row     -> set_direction(YGFlexDirectionRow)        the direction)
//   Box     -> (plain container: layout attrs only)
//   Text    -> set_text(text) + set_text_color(color)
//   Button  -> set_text(label) + set_focusable(true) + set_role("button")
//
// Layout attrs (width/height/flex_grow/gap) lower to the matching Component
// setters on every element that declares them; `color` lowers to set_color on
// containers and set_text_color on Text. x:Name becomes a typed member of the
// generated struct.
//
// Codegen trusts the schema validator (the CLI only generates zero-diagnostic
// documents); unknown elements/attributes are rejected here anyway.
// ============================================================================

#include "codegen.hpp"
#include "lexer.hpp"  // detail::is_valid_float_literal / is_hex_color_literal /
                      // is_valid_identifier (the grammar re-checks)

#include <cctype>
#include <filesystem>
#include <sstream>

namespace xamlc {
namespace {

const Attribute* find_attribute(const ElementNode& node, const std::string& name) {
    for (const Attribute& attr : node.attributes) {
        if (attr.name == name) {
            return &attr;
        }
    }
    return nullptr;
}

bool is_known_element(const std::string& tag) {
    return tag == "Column" || tag == "Row" || tag == "Box" || tag == "Text" ||
           tag == "Button";
}

// ---------------------------------------------------------------------------
// Literal formatting
// ---------------------------------------------------------------------------

/// "24" -> "24.0f", "1.5" -> "1.5f", "1e3" -> "1e3f". The parse-time float
/// grammar already accepted the value; this is the codegen-side re-check
/// (defense in depth — codegen never emits an unvalidated literal).
std::string float_literal(const std::string& value) {
    if (!detail::is_valid_float_literal(value)) {
        throw std::runtime_error(
            "codegen: expected a numeric attribute value, got '" + value + "'");
    }
    if (value.find_first_of(".eE") == std::string::npos) {
        return value + ".0f";
    }
    return value + "f";
}

/// "#RRGGBB" -> "0xFFRRGGBBu" (opaque), "#AARRGGBB" -> "0xAARRGGBBu". The hex
/// division happens HERE, at codegen time — the generated header carries the
/// final uint32 literal, never a runtime string parse.
std::string color_literal(const std::string& value) {
    if (!detail::is_hex_color_literal(value)) {
        throw std::runtime_error(
            "codegen: expected a #RRGGBB or #AARRGGBB color, got '" + value + "'");
    }
    const std::string hex = value.substr(1);  // drop the '#'
    if (hex.size() == 6) {
        return "0xFF" + hex + "u";
    }
    return "0x" + hex + "u";
}

/// Escape a XAML attribute value into a C++ string literal body.
std::string cxx_string_literal(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 2);
    out += '"';
    for (const char c : value) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    out += '"';
    return out;
}

// ---------------------------------------------------------------------------
// Naming helpers
// ---------------------------------------------------------------------------

/// "simple_view" -> "SimpleView". Non-alphanumerics separate words; the first
/// letter of every word is upper-cased. (Legacy xamlc's proven helper.)
std::string pascal_case(const std::string& stem) {
    std::string out;
    bool upper_next = true;
    for (const char c : stem) {
        const auto uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) != 0) {
            out += upper_next ? static_cast<char>(std::toupper(uc))
                              : static_cast<char>(std::tolower(uc));
            upper_next = false;
        } else {
            upper_next = true;
        }
    }
    if (out.empty()) {
        out = "GeneratedView";
    }
    if (std::isdigit(static_cast<unsigned char>(out[0])) != 0) {
        out.insert(out.begin(), 'X');  // identifiers may not start with a digit
    }
    return out;
}

/// Source path -> the header's include guard.
std::string include_guard_for(const std::string& source_path) {
    const std::filesystem::path p(source_path);
    const std::string stem = p.stem().string();
    std::string guard;
    for (const char c : stem) {
        const auto uc = static_cast<unsigned char>(c);
        guard += (std::isalnum(uc) != 0) ? static_cast<char>(std::toupper(uc)) : '_';
    }
    if (guard.empty()) {
        guard = "VIEW";
    }
    return "XAMLC_GENERATED_" + guard + "_HPP";
}

// ---------------------------------------------------------------------------
// The emitter
// ---------------------------------------------------------------------------

struct Emitter {
    std::ostringstream body;
    int next_index = 0;
    // x:Name declarations in document order (the struct's members).
    std::vector<std::string> named;

    /// Lower one element: create the node, apply its lowered setters, wire its
    /// children (recursively — the parent wires each child right after the
    /// child is configured). Returns the node's temp name.
    std::string emit_element(const ElementNode& node, bool is_root) {
        if (!is_known_element(node.name)) {
            throw std::runtime_error("codegen: unsupported element <" + node.name + ">");
        }
        // The body rides inside the generated build() method — 8-space indent.
        const std::string temp = "node_" + std::to_string(next_index++);
        body << "        auto " << temp
             << " = std::make_shared<diesel::Component>();\n";

        // --- element-specific semantics -------------------------------------
        if (node.name == "Column") {
            body << "        " << temp << "->set_direction(YGFlexDirectionColumn);\n";
        } else if (node.name == "Row") {
            body << "        " << temp << "->set_direction(YGFlexDirectionRow);\n";
        } else if (node.name == "Text") {
            if (const Attribute* text = find_attribute(node, "text")) {
                body << "        " << temp << "->set_text("
                     << cxx_string_literal(text->value) << ");\n";
            }
            if (const Attribute* color = find_attribute(node, "color")) {
                body << "        " << temp << "->set_text_color("
                     << color_literal(color->value) << ");\n";
            }
        } else if (node.name == "Button") {
            if (const Attribute* label = find_attribute(node, "label")) {
                body << "        " << temp << "->set_text("
                     << cxx_string_literal(label->value) << ");\n";
            }
            body << "        " << temp << "->set_focusable(true);\n";
            body << "        " << temp << "->set_role(\"button\");\n";
        }

        // --- layout attrs + color (every element that declares them) ---------
        // Text's `color` already lowered to set_text_color above; containers'
        // `color` lowers to set_color here.
        for (const Attribute& attr : node.attributes) {
            if (attr.name == "width") {
                body << "        " << temp << "->set_width(" << float_literal(attr.value) << ");\n";
            } else if (attr.name == "height") {
                body << "        " << temp << "->set_height(" << float_literal(attr.value) << ");\n";
            } else if (attr.name == "flex_grow") {
                body << "        " << temp << "->set_flex_grow(" << float_literal(attr.value) << ");\n";
            } else if (attr.name == "gap") {
                body << "        " << temp << "->set_gap(" << float_literal(attr.value) << ");\n";
            } else if (attr.name == "color" && node.name != "Text") {
                body << "        " << temp << "->set_color(" << color_literal(attr.value) << ");\n";
            }
        }

        // --- the schema already rejected unknown attributes; codegen re-checks
        //     (defense in depth) — an unlowered attribute is a bug, never a
        //     silent drop. -----------------------------------------------------------------
        for (const Attribute& attr : node.attributes) {
            const bool consumed =
                attr.name == "width" || attr.name == "height" ||
                attr.name == "flex_grow" || attr.name == "gap" ||
                attr.name == "color" || attr.name == "x:Name" ||
                (node.name == "Text" && attr.name == "text") ||
                (node.name == "Button" && attr.name == "label");
            if (!consumed) {
                throw std::runtime_error("codegen: unsupported attribute '" +
                                         attr.name + "' on element <" + node.name + ">");
            }
        }

        // --- x:Name handle (and the root member) -----------------------------
        if (is_root) {
            body << "        view.root = " << temp << ";\n";
        }
        if (const Attribute* name_attr = find_attribute(node, "x:Name")) {
            if (!detail::is_valid_identifier(name_attr->value)) {
                throw std::runtime_error("codegen: invalid x:Name '" +
                                         name_attr->value + "'");
            }
            named.push_back(name_attr->value);
            body << "        view." << name_attr->value << " = " << temp << ";\n";
        }

        // --- children (document order == visual order; add_child appends) ----
        for (const ElementNode& child : node.children) {
            const std::string child_temp = emit_element(child, false);
            body << "        " << temp << "->add_child(" << child_temp << ");\n";
        }
        return temp;
    }
};

}  // namespace

std::string generate(const Document& doc, const CodegenOptions& options) {
    if (!doc.diagnostics.empty()) {
        throw std::runtime_error(
            "codegen: document has diagnostics; refusing to generate");
    }
    if (!doc.root.has_value()) {
        throw std::runtime_error("codegen: document has no root element");
    }

    // --- struct naming: PascalCase from the file name stem ------------------
    const std::string struct_name =
        pascal_case(std::filesystem::path(options.source_path).stem().string());

    Emitter em;
    em.emit_element(*doc.root, /*is_root=*/true);

    // --- assemble the header -------------------------------------------------
    std::ostringstream h;
    h << "// ==========================================================================\n"
      << "//  Generated by xamlc -- DO NOT EDIT.\n"
      << "//  Source: " << (options.source_path.empty() ? std::string("<input>")
                                                        : options.source_path)
      << "\n"
      << "// ==========================================================================\n\n";

    const std::string guard = include_guard_for(options.source_path);
    h << "#ifndef " << guard << "\n#define " << guard << "\n\n";

    h << "#include <diesel/component.hpp>\n"
      << "\n"
      << "#include <memory>\n"
      << "#include <string>\n\n";

    h << "struct " << struct_name << " {\n";
    h << "    std::shared_ptr<diesel::Component> root;\n";
    for (const std::string& name : em.named) {
        h << "    std::shared_ptr<diesel::Component> " << name << ";\n";
    }
    h << "\n";
    h << "    static " << struct_name << " build() {\n";
    h << "        " << struct_name << " view;\n";
    h << em.body.str();
    h << "        return view;\n";
    h << "    }\n";
    h << "};\n\n";

    h << "#endif  // " << guard << "\n";
    return h.str();
}

}  // namespace xamlc