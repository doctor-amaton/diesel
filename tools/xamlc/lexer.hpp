// tools/xamlc/lexer.hpp
// ============================================================================
// D5f — xamlc XML/XAML tokenizer, ported from legacy diesel-calc's xamlc
// (the M13 frontend). Zero dependencies, TOTAL (never throws): malformed byte
// sequences are tokenized permissively and rejected later by the parser/
// validator, which keeps error recovery in exactly one place (the inherited
// "total parsers only" invariant).
//
// PORT NOTE: identical to the legacy lexer — it is schema-agnostic and
// backend-agnostic pure tokenization.
// ============================================================================

#ifndef XAMLC_LEXER_HPP
#define XAMLC_LEXER_HPP

#include "ast.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xamlc {

/// Token kinds produced by the lexer. The parser combines these raw pieces
/// into well-formed structure (this mirrors how real XML parsers work).
enum class TokenKind {
    Open,     ///< '<'
    Slash,    ///< '/'
    Close,    ///< '>'
    Name,     ///< element/attribute name (may contain ':' prefixes)
    Assign,   ///< '='
    String,   ///< "quoted" or 'quoted' attribute value (entities decoded)
    Text,     ///< character data outside of tags
    Comment,  ///< <!-- ... -->
    PI,       ///< <? ... ?>
    Eof,      ///< end of input (always the final token)
};

struct Token {
    TokenKind kind = TokenKind::Eof;
    std::string name;   ///< Name token text; empty for other kinds.
    std::string value;  ///< String token decoded value; empty otherwise.
    SourceLocation loc;  ///< Location of the token start.
};

namespace detail {

inline bool is_name_start(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u == '_' ||
           u == ':' || u >= 0x80;
}

inline bool is_name_char(char c) {
    return is_name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

inline bool is_whitespace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/// Append a Unicode code point as UTF-8 (for numeric character references).
inline void append_utf8(std::string& out, unsigned int cp) {
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

inline int hex_value(char h) {
    if (h >= '0' && h <= '9') return h - '0';
    if (h >= 'a' && h <= 'f') return h - 'a' + 10;
    if (h >= 'A' && h <= 'F') return h - 'A' + 10;
    return -1;
}

/// Decode XML character references (&amp; &lt; &gt; &quot; &apos; &#dd; &#xhh;)
/// inside attribute values and text content. Unknown references pass through
/// verbatim (the parser/validator layer decides whether that is acceptable).
inline std::string decode_entities(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        if (s[i] == '&') {
            const std::size_t semi = s.find(';', i + 1);
            if (semi != std::string_view::npos && semi - i <= 32) {
                const std::string_view ent = s.substr(i + 1, semi - i - 1);
                if (ent == "amp") { out.push_back('&'); i = semi + 1; continue; }
                if (ent == "lt")  { out.push_back('<'); i = semi + 1; continue; }
                if (ent == "gt")  { out.push_back('>'); i = semi + 1; continue; }
                if (ent == "quot"){ out.push_back('"'); i = semi + 1; continue; }
                if (ent == "apos"){ out.push_back('\''); i = semi + 1; continue; }
                if (ent.size() > 1 && ent[0] == '#') {
                    unsigned int cp = 0;
                    bool ok = true;
                    if (ent.size() > 2 && (ent[1] == 'x' || ent[1] == 'X')) {
                        for (std::size_t k = 2; k < ent.size(); ++k) {
                            const int v = hex_value(ent[k]);
                            if (v < 0) { ok = false; break; }
                            cp = cp * 16u + static_cast<unsigned int>(v);
                            if (cp > 0x10FFFFu) { ok = false; break; }
                        }
                    } else {
                        for (std::size_t k = 1; k < ent.size(); ++k) {
                            const char d = ent[k];
                            if (d < '0' || d > '9') { ok = false; break; }
                            cp = cp * 10u + static_cast<unsigned int>(d - '0');
                            if (cp > 0x10FFFFu) { ok = false; break; }
                        }
                    }
                    if (ok && !ent.empty()) {
                        append_utf8(out, cp);
                        i = semi + 1;
                        continue;
                    }
                }
            }
        }
        out.push_back(s[i]);
        ++i;
    }
    return out;
}

inline bool contains(const std::vector<std::string>& v, const std::string& s) {
    for (const auto& entry : v) {
        if (entry == s) return true;
    }
    return false;
}

inline std::string trim(std::string_view s) {
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && is_whitespace(s[b])) ++b;
    while (e > b && is_whitespace(s[e - 1])) --e;
    return std::string(s.substr(b, e - b));
}

inline bool is_whitespace_only(std::string_view s) {
    for (const char c : s) {
        if (!is_whitespace(c)) return false;
    }
    return true;
}

/// C++ identifier grammar: [A-Za-z_][A-Za-z0-9_]*. Shared by the parser's
/// schema validator (x:Name handler names) and the codegen's identifier checks.
inline bool is_valid_identifier(std::string_view s) {
    if (s.empty()) return false;
    const auto first = s[0];
    if (!((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z') ||
          first == '_')) {
        return false;
    }
    for (const char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

/// C++ float-literal grammar: [+-]?(\d+(\.\d*)?|\.\d+)([eE][+-]?\d+)?
/// (no inf/nan — declarative styles stay boringly numeric). Shared by the
/// parser's numeric-attribute validation and mirrored by codegen.
inline bool is_valid_float_literal(std::string_view s) {
    std::size_t i = 0;
    const std::size_t n = s.size();
    if (i < n && (s[i] == '+' || s[i] == '-')) ++i;
    std::size_t digits = 0;
    while (i < n && s[i] >= '0' && s[i] <= '9') { ++i; ++digits; }
    if (i < n && s[i] == '.') {
        ++i;
        while (i < n && s[i] >= '0' && s[i] <= '9') { ++i; ++digits; }
    }
    if (digits == 0) return false;  // need at least one digit overall
    if (i < n && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < n && (s[i] == '+' || s[i] == '-')) ++i;
        std::size_t exp_digits = 0;
        while (i < n && s[i] >= '0' && s[i] <= '9') { ++i; ++exp_digits; }
        if (exp_digits == 0) return false;  // empty exponent is not a literal
    }
    return i == n;
}

inline bool is_hex_digit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/// Style surface: '#' followed by exactly 6 (#RRGGBB) or 8 (#AARRGGBB)
/// hex digits. Anything else is a parse diagnostic, never a silent fallback.
inline bool is_hex_color_literal(std::string_view s) {
    if (s.size() < 2 || s[0] != '#') return false;
    const std::size_t hex_digits = s.size() - 1;
    if (hex_digits != 6 && hex_digits != 8) return false;
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (!is_hex_digit(s[i])) return false;
    }
    return true;
}

}  // namespace detail

/// Tokenize an entire XAML source buffer. The returned vector always ends
/// with exactly one Eof token.
inline std::vector<Token> lex(const std::string& source) {
    std::vector<Token> tokens;
    std::size_t i = 0;
    int line = 1;
    int column = 1;
    bool in_tag = false;

    auto loc_here = [&]() { return SourceLocation{line, column}; };

    auto advance = [&]() {
        const unsigned char u = static_cast<unsigned char>(source[i]);
        if ((u & 0xC0) == 0x80) {
            // UTF-8 continuation byte: part of the current character — no column step.
        } else if (u == '\n') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
        ++i;
    };

    while (i < source.size()) {
        const char c = source[i];

        if (!in_tag) {
            if (c == '<') {
                if (source.compare(i, 4, "<!--") == 0) {
                    tokens.push_back(Token{TokenKind::Comment, "", "", loc_here()});
                    for (int k = 0; k < 4; ++k) advance();
                    while (i < source.size() && source.compare(i, 3, "-->") != 0) advance();
                    if (i < source.size()) {
                        for (int k = 0; k < 3; ++k) advance();
                    }
                    continue;
                }
                if (source.compare(i, 2, "<?") == 0) {
                    // Processing instruction (e.g. <?xml ... ?>): skip to '?>'.
                    tokens.push_back(Token{TokenKind::PI, "", "", loc_here()});
                    for (int k = 0; k < 2; ++k) advance();
                    while (i < source.size() && source.compare(i, 2, "?>") != 0) advance();
                    if (i < source.size()) {
                        for (int k = 0; k < 2; ++k) advance();
                    }
                    continue;
                }
                if (source.compare(i, 2, "<!") == 0) {
                    // DOCTYPE or other declaration: skip permissively to '>'.
                    tokens.push_back(Token{TokenKind::Comment, "", "", loc_here()});
                    for (int k = 0; k < 2; ++k) advance();
                    while (i < source.size() && source[i] != '>') advance();
                    if (i < source.size()) advance();
                    continue;
                }
                tokens.push_back(Token{TokenKind::Open, "", "", loc_here()});
                advance();
                in_tag = true;
                continue;
            }

            // Character data: everything up to the next '<'.
            const SourceLocation start = loc_here();
            const std::size_t start_i = i;
            while (i < source.size() && source[i] != '<') advance();
            tokens.push_back(Token{TokenKind::Text, "",
                                   detail::decode_entities(source.substr(start_i, i - start_i)),
                                   start});
            continue;
        }

        // --- Inside a start tag -------------------------------------------------
        if (detail::is_whitespace(c)) {
            advance();
            continue;
        }
        if (c == '<') {
            // Permissive: emit it; the parser reports the structural error.
            tokens.push_back(Token{TokenKind::Open, "", "", loc_here()});
            advance();
            continue;
        }
        if (c == '>') {
            tokens.push_back(Token{TokenKind::Close, "", "", loc_here()});
            advance();
            in_tag = false;
            continue;
        }
        if (c == '/') {
            tokens.push_back(Token{TokenKind::Slash, "", "", loc_here()});
            advance();
            continue;
        }
        if (c == '=') {
            tokens.push_back(Token{TokenKind::Assign, "", "", loc_here()});
            advance();
            continue;
        }
        if (c == '"' || c == '\'') {
            const SourceLocation start = loc_here();
            const char quote = c;
            advance();
            const std::size_t start_i = i;
            while (i < source.size() && source[i] != quote) advance();
            tokens.push_back(Token{TokenKind::String, "",
                                   detail::decode_entities(source.substr(start_i, i - start_i)),
                                   start});
            if (i < source.size()) advance();  // closing quote
            continue;
        }
        if (detail::is_name_start(c)) {
            const SourceLocation start = loc_here();
            const std::size_t start_i = i;
            while (i < source.size() && detail::is_name_char(source[i])) advance();
            tokens.push_back(Token{TokenKind::Name,
                                   source.substr(start_i, i - start_i), "", start});
            continue;
        }

        // Stray byte inside a tag: surface it as a Name so the parser can
        // diagnose it (missing value / unknown attribute) instead of silently
        // swallowing malformed input.
        tokens.push_back(Token{TokenKind::Name, std::string(1, c), "", loc_here()});
        advance();
    }

    tokens.push_back(Token{TokenKind::Eof, "", "", loc_here()});
    return tokens;
}

}  // namespace xamlc

#endif  // XAMLC_LEXER_HPP