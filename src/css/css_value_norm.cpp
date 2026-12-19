#include "css/css_value_norm.hpp"
#include "common/portability.hpp"

#include <algorithm>
#include <array>
#include <unordered_set>

namespace eidos::css::detail {
namespace {

constexpr bool is_hex(char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr bool is_token_boundary_before(char c) noexcept {
    return c == ' ' || c == ',' || c == '(' || c == ':' || c == '/';
}

constexpr bool is_token_boundary_after(char c) noexcept {
    return c == ' ' || c == ',' || c == ')' || c == ';';
}

constexpr bool is_ident_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_';
}

std::string collapse_ws_and_quotes(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool in_space = true;
    char quote = 0;
    for (size_t i = 0; i < raw.size(); ++i) {
        const char c = raw[i];
        if (quote != 0) {
            if (c == '\\' && i + 1 < raw.size()) {
                const char next = raw[i + 1];
                if (quote == '\'' && next == '\'') {
                    out.push_back('\'');
                } else if (quote == '\'' && next == '"') {
                    out.append("\\\"");
                } else {
                    out.push_back(c);
                    out.push_back(next);
                }
                ++i;
                continue;
            }
            if (c == quote) {
                out.push_back('"');
                quote = 0;
            } else if (quote == '\'' && c == '"') {
                out.append("\\\"");
            } else {
                out.push_back(c);
            }
            in_space = false;
            continue;
        }

        if (c == '\'' || c == '"') {
            quote = c;
            out.push_back('"');
            in_space = false;
        } else if (common::ascii_isspace(static_cast<unsigned char>(c))) {
            if (!in_space) {
                out.push_back(' ');
                in_space = true;
            }
        } else {
            out.push_back(c);
            in_space = false;
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

constexpr std::array<std::string_view, 12> kZeroUnits = {
    "px", "em", "rem", "pt", "pc", "in", "cm", "mm", "ex", "ch", "vh", "vw"
};

bool is_zero_unit_suffix(std::string_view unit) noexcept {
    if (unit == "%") {
        return true;
    }
    for (const auto u : kZeroUnits) {
        if (common::ascii_iequals(unit, u)) {
            return true;
        }
    }
    return false;
}

std::string_view strip_vendor_prefix(std::string_view bare_prop) noexcept {
    constexpr std::array<std::string_view, 4> kPrefixes = {
        "-webkit-", "-moz-", "-ms-", "-o-"
    };
    for (const auto p : kPrefixes) {
        if (bare_prop.starts_with(p)) {
            return bare_prop.substr(p.size());
        }
    }
    return {};
}

} // namespace

std::string normalize_css_value(std::string_view raw) {
    const std::string base = collapse_ws_and_quotes(raw);
    if (base.empty()) {
        return base;
    }

    std::string out;
    out.reserve(base.size() + 8);
    bool in_quote = false;
    int calc_depth = 0;
    int paren_depth = 0;
    std::vector<int> calc_parens;

    for (size_t i = 0; i < base.size(); ++i) {
        const char c = base[i];
        if (in_quote) {
            out.push_back(c);
            if (c == '\\' && i + 1 < base.size()) {
                out.push_back(base[++i]);
            } else if (c == '"') {
                in_quote = false;
            }
            continue;
        }
        if (c == '"') {
            in_quote = true;
            out.push_back(c);
            continue;
        }

        // Track calc(...) nesting so 0px inside calc() is preserved.
        if (c == '(') {
            ++paren_depth;
            if (i >= 4 && common::ascii_iequals(std::string_view(base).substr(i - 4, 4), "calc")) {
                calc_parens.push_back(paren_depth);
                ++calc_depth;
            }
            out.push_back(c);
            continue;
        }
        if (c == ')') {
            if (!calc_parens.empty() && calc_parens.back() == paren_depth) {
                calc_parens.pop_back();
                --calc_depth;
            }
            if (paren_depth > 0) {
                --paren_depth;
            }
            out.push_back(c);
            continue;
        }

        // Normalize hex colors: #FFF -> #ffffff, #AbC -> #aabbcc
        if (c == '#' && (i == 0 || is_token_boundary_before(base[i - 1]))) {
            size_t j = i + 1;
            while (j < base.size() && is_hex(base[j])) {
                ++j;
            }
            const size_t hex_len = j - (i + 1);
            const bool boundary_after = (j == base.size()) || !is_ident_char(base[j]);
            if (boundary_after && (hex_len == 3 || hex_len == 4 || hex_len == 6 || hex_len == 8)) {
                out.push_back('#');
                if (hex_len == 3 || hex_len == 4) {
                    for (size_t k = i + 1; k < j; ++k) {
                        const char lc = static_cast<char>(common::ascii_tolower(static_cast<unsigned char>(base[k])));
                        out.push_back(lc);
                        out.push_back(lc);
                    }
                } else {
                    for (size_t k = i + 1; k < j; ++k) {
                        out.push_back(static_cast<char>(common::ascii_tolower(static_cast<unsigned char>(base[k]))));
                    }
                }
                i = j - 1;
                continue;
            }
        }

        // Strip units on standalone zero lengths outside calc()
        if (calc_depth == 0 && c == '0' &&
            (i == 0 || is_token_boundary_before(base[i - 1]))) {
            size_t j = i + 1;
            while (j < base.size() && base[j] == '0') {
                ++j;
            }
            if (j + 1 < base.size() && base[j] == '.' && base[j + 1] == '0') {
                j += 2;
                while (j < base.size() && base[j] == '0') {
                    ++j;
                }
            }
            // Must not be 0.5px or 01
            if (j < base.size() && (base[j] < '0' || base[j] > '9') && base[j] != '.') {
                size_t uend = j;
                if (base[uend] == '%') {
                    ++uend;
                } else {
                    while (uend < base.size() &&
                           ((base[uend] >= 'a' && base[uend] <= 'z') ||
                            (base[uend] >= 'A' && base[uend] <= 'Z'))) {
                        ++uend;
                    }
                }
                const size_t ulen = uend - j;
                const bool after_ok = (uend == base.size()) || is_token_boundary_after(base[uend]);
                if (ulen > 0 && after_ok &&
                    is_zero_unit_suffix(std::string_view(base).substr(j, ulen))) {
                    out.push_back('0');
                    i = uend - 1;
                    continue;
                }
            }
        }

        out.push_back(c);
    }
    return out;
}

void strip_redundant_vendor_prefixes(std::vector<CssDeclaration> &decls) {
    if (decls.size() < 2) {
        return;
    }
    std::unordered_set<std::string> present;
    present.reserve(decls.size());
    for (const auto &d : decls) {
        present.insert(d.property);
    }

    decls.erase(
        std::remove_if(decls.begin(), decls.end(), [&](const CssDeclaration &d) {
            const size_t bar = d.property.rfind('|');
            const std::string_view scope =
                (bar == std::string::npos) ? std::string_view{} : std::string_view(d.property).substr(0, bar + 1);
            const std::string_view bare =
                (bar == std::string::npos) ? std::string_view(d.property) : std::string_view(d.property).substr(bar + 1);
            const std::string_view unprefixed = strip_vendor_prefix(bare);
            if (unprefixed.empty()) {
                return false;
            }
            std::string target;
            target.reserve(scope.size() + unprefixed.size());
            target.append(scope);
            target.append(unprefixed);
            return present.find(target) != present.end();
        }),
        decls.end());
}

} // namespace eidos::css::detail
