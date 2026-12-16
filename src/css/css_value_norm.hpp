#pragma once

#include "eidos_css.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace eidos::css::detail {

/// Normalize a CSS declaration value deterministically:
/// - collapse ASCII whitespace
/// - normalize single-quoted string literals to double-quoted
/// - lowercase hex colors and expand #rgb -> #rrggbb, #rgba -> #rrggbbaa
/// - strip units on standalone zero lengths (e.g. 0px, 0rem, 0% -> 0) outside calc()
[[nodiscard]] std::string normalize_css_value(std::string_view raw);

/// Remove redundant vendor-prefixed properties (-webkit-, -moz-, -ms-, -o-)
/// when the corresponding unprefixed property exists within the same scope.
void strip_redundant_vendor_prefixes(std::vector<CssDeclaration> &decls);

} // namespace eidos::css::detail
