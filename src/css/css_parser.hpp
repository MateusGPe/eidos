#pragma once

#include "eidos_css.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <Document.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace eidos::css::detail {

struct InlineStyleNode {
    std::string tag;
    std::string parent_tag;
    uint16_t depth = 0;
    std::string style_attr;
};

/// Canonicalize a declaration list in-place:
/// - lowercase property names, normalize value whitespace
/// - resolve duplicate properties in cascade order (respecting !important)
/// - sort lexicographically by property name
void canonicalize_declarations(std::vector<CssDeclaration> &decls);

/// Parse a CSS stylesheet buffer via Lexbor and merge class declarations in cascade order.
/// Returns true if Lexbor initialized and parsed without fatal allocation errors.
[[nodiscard]] bool parse_stylesheet_classes(
    std::string_view css_text,
    std::unordered_map<std::string, std::vector<CssDeclaration>> &out_class_decls);

/// Parse an inline `style="..."` declaration list via Lexbor and canonicalize.
[[nodiscard]] bool parse_inline_declarations(
    std::string_view style_attr,
    std::vector<CssDeclaration> &out_decls);

/// Parse a batch of inline `style="..."` attributes reusing a single Lexbor parser & memory pool.
/// Calls `on_parsed(idx, decls)` for each non-empty parsed declaration list.
void parse_inline_declarations_batch(
    const std::vector<InlineStyleNode> &nodes,
    std::vector<std::vector<CssDeclaration>> &out_per_node);

/// Extract embedded `<style>` contents, `<link rel="stylesheet" href="...">` hrefs,
/// and inline `style="..."` attributes directly from the lxml2-query Document.
void extract_doc_css_sources(
    const Document &doc,
    bool include_inline_styles,
    std::vector<std::string> &out_style_blocks,
    std::vector<std::string> &out_stylesheet_hrefs,
    std::vector<InlineStyleNode> &out_inline_styles);

} // namespace eidos::css::detail
