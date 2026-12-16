#pragma once

#include "css/css_parser.hpp"

#include <lexbor/css/css.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace eidos::css::detail {

[[nodiscard]] std::string ascii_lower(std::string_view s);
[[nodiscard]] std::string normalize_ws(std::string_view s);

void extract_declarations_from_list(
    const lxb_css_rule_declaration_list_t *list,
    std::vector<CssDeclaration> &out);

void walk_rule(
    lxb_css_parser_t *parser,
    const lxb_css_rule_t *rule,
    std::string_view at_scope,
    size_t depth,
    std::unordered_map<std::string, std::vector<CssDeclaration>> &out_class_decls);

} // namespace eidos::css::detail
