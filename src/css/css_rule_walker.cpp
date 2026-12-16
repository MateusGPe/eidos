#include "css/css_rule_walker.hpp"
#include "common/portability.hpp"

#include <algorithm>
#include <unordered_set>

namespace eidos::css::detail {
namespace {

lxb_status_t append_str_cb(const lxb_char_t *data, size_t len, void *ctx) {
    if (data != nullptr && len > 0 && ctx != nullptr) {
        auto *out = static_cast<std::string *>(ctx);
        out->append(reinterpret_cast<const char *>(data), len);
    }
    return LXB_STATUS_OK;
}

bool iequals(std::string_view a, std::string_view b) noexcept {
    return common::ascii_iequals(a, b);
}

struct SubjectTarget {
    std::string class_name;
    std::string pseudo_scope;
};

void collect_subject_targets(
    const lxb_css_selector_list_t *list,
    std::vector<SubjectTarget> &out_targets) {
    std::unordered_set<std::string> seen;
    for (const lxb_css_selector_list_t *sl = list; sl != nullptr; sl = sl->next) {
        if (sl->first == nullptr) {
            continue;
        }
        const lxb_css_selector_t *subject_start = sl->first;
        for (const lxb_css_selector_t *sel = sl->first->next; sel != nullptr; sel = sel->next) {
            const bool is_pseudo_el =
                sel->type == LXB_CSS_SELECTOR_TYPE_PSEUDO_ELEMENT ||
                sel->type == LXB_CSS_SELECTOR_TYPE_PSEUDO_ELEMENT_FUNCTION;
            if (!is_pseudo_el && sel->combinator != LXB_CSS_SELECTOR_COMBINATOR_CLOSE) {
                subject_start = sel;
            }
        }

        std::vector<std::string> classes;
        std::vector<std::string> pseudos;
        for (const lxb_css_selector_t *sel = subject_start; sel != nullptr; sel = sel->next) {
            if (sel->type == LXB_CSS_SELECTOR_TYPE_CLASS &&
                sel->name.data != nullptr && sel->name.length > 0) {
                classes.emplace_back(reinterpret_cast<const char *>(sel->name.data), sel->name.length);
            } else if ((sel->type == LXB_CSS_SELECTOR_TYPE_PSEUDO_CLASS ||
                        sel->type == LXB_CSS_SELECTOR_TYPE_PSEUDO_CLASS_FUNCTION) &&
                       sel->name.data != nullptr && sel->name.length > 0) {
                std::string p = ":" + ascii_lower(std::string_view(
                                          reinterpret_cast<const char *>(sel->name.data),
                                          sel->name.length));
                pseudos.push_back(std::move(p));
            } else if ((sel->type == LXB_CSS_SELECTOR_TYPE_PSEUDO_ELEMENT ||
                        sel->type == LXB_CSS_SELECTOR_TYPE_PSEUDO_ELEMENT_FUNCTION) &&
                       sel->name.data != nullptr && sel->name.length > 0) {
                std::string p = "::" + ascii_lower(std::string_view(
                                           reinterpret_cast<const char *>(sel->name.data),
                                           sel->name.length));
                pseudos.push_back(std::move(p));
            }
        }
        if (classes.empty()) {
            continue;
        }
        std::sort(pseudos.begin(), pseudos.end());
        pseudos.erase(std::unique(pseudos.begin(), pseudos.end()), pseudos.end());
        std::string pseudo_scope;
        for (const auto &p : pseudos) {
            pseudo_scope.append(p);
        }
        for (auto &cls : classes) {
            std::string key = cls + "|" + pseudo_scope;
            if (seen.insert(key).second) {
                out_targets.push_back(SubjectTarget{std::move(cls), pseudo_scope});
            }
        }
    }
}

std::string_view unwrap_at_rule_block(std::string_view raw) noexcept {
    while (!raw.empty() && common::ascii_isspace(static_cast<unsigned char>(raw.front()))) {
        raw.remove_prefix(1);
    }
    while (!raw.empty() && common::ascii_isspace(static_cast<unsigned char>(raw.back()))) {
        raw.remove_suffix(1);
    }
    if (raw.size() >= 2 && raw.front() == '{' && raw.back() == '}') {
        raw.remove_prefix(1);
        raw.remove_suffix(1);
    }
    return raw;
}

constexpr size_t kMaxAtRuleDepth = 6;

constexpr bool is_css_ident_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_';
}

void attribute_declarations(
    const std::vector<SubjectTarget> &targets,
    const std::vector<CssDeclaration> &decls,
    std::string_view at_scope,
    std::unordered_map<std::string, std::vector<CssDeclaration>> &out_class_decls) {
    if (targets.empty() || decls.empty()) {
        return;
    }
    for (const auto &t : targets) {
        std::string scope_prefix;
        if (!at_scope.empty() && !t.pseudo_scope.empty()) {
            scope_prefix.reserve(at_scope.size() + t.pseudo_scope.size() + 1);
            scope_prefix.append(at_scope);
            scope_prefix.append(t.pseudo_scope);
            scope_prefix.push_back('|');
        } else if (!at_scope.empty()) {
            scope_prefix = std::string(at_scope) + "|";
        } else if (!t.pseudo_scope.empty()) {
            scope_prefix = t.pseudo_scope + "|";
        }
        auto &dst = out_class_decls[t.class_name];
        if (scope_prefix.empty()) {
            dst.insert(dst.end(), decls.begin(), decls.end());
        } else {
            dst.reserve(dst.size() + decls.size());
            for (const auto &d : decls) {
                dst.push_back(CssDeclaration{
                    scope_prefix + d.property, d.value, d.important});
            }
        }
    }
}

void collect_bad_style_pseudo_element_targets(
    std::string_view raw_selectors,
    std::vector<SubjectTarget> &out_targets) {
    if (raw_selectors.find("::") == std::string_view::npos) {
        return;
    }
    std::unordered_set<std::string> seen;

    auto process_single_selector = [&](std::string_view sel) {
        while (!sel.empty() && common::ascii_isspace(static_cast<unsigned char>(sel.front()))) {
            sel.remove_prefix(1);
        }
        while (!sel.empty() && common::ascii_isspace(static_cast<unsigned char>(sel.back()))) {
            sel.remove_suffix(1);
        }
        if (sel.empty()) {
            return;
        }
        int paren = 0;
        int bracket = 0;
        char quote = 0;
        size_t subject_pos = 0;
        for (size_t i = 0; i < sel.size(); ++i) {
            const char c = sel[i];
            if (quote != 0) {
                if (c == '\\' && i + 1 < sel.size()) {
                    ++i;
                } else if (c == quote) {
                    quote = 0;
                }
                continue;
            }
            if (c == '\'' || c == '"') {
                quote = c;
            } else if (c == '(') {
                ++paren;
            } else if (c == ')' && paren > 0) {
                --paren;
            } else if (c == '[') {
                ++bracket;
            } else if (c == ']' && bracket > 0) {
                --bracket;
            } else if (paren == 0 && bracket == 0 &&
                       (common::ascii_isspace(static_cast<unsigned char>(c)) ||
                        c == '>' || c == '+' || c == '~')) {
                subject_pos = i + 1;
            }
        }

        const std::string_view subject = sel.substr(subject_pos);
        std::vector<std::string> classes;
        std::vector<std::string> pseudos;
        bool has_pseudo_element = false;

        for (size_t i = 0; i < subject.size();) {
            if (subject[i] == '.' && i + 1 < subject.size() && is_css_ident_char(subject[i + 1])) {
                size_t j = i + 1;
                while (j < subject.size() && is_css_ident_char(subject[j])) {
                    ++j;
                }
                classes.emplace_back(subject.substr(i + 1, j - (i + 1)));
                i = j;
            } else if (subject[i] == ':') {
                const bool is_double = (i + 1 < subject.size() && subject[i + 1] == ':');
                size_t start = i + (is_double ? 2 : 1);
                size_t j = start;
                while (j < subject.size() && is_css_ident_char(subject[j])) {
                    ++j;
                }
                if (j > start) {
                    std::string p = (is_double ? "::" : ":") + ascii_lower(subject.substr(start, j - start));
                    pseudos.push_back(std::move(p));
                    if (is_double) {
                        has_pseudo_element = true;
                    }
                }
                i = j;
            } else {
                ++i;
            }
        }

        if (!has_pseudo_element || classes.empty()) {
            return;
        }
        std::sort(pseudos.begin(), pseudos.end());
        pseudos.erase(std::unique(pseudos.begin(), pseudos.end()), pseudos.end());
        std::string pseudo_scope;
        for (const auto &p : pseudos) {
            pseudo_scope.append(p);
        }
        for (auto &cls : classes) {
            std::string key = cls + "|" + pseudo_scope;
            if (seen.insert(key).second) {
                out_targets.push_back(SubjectTarget{std::move(cls), pseudo_scope});
            }
        }
    };

    int paren = 0;
    int bracket = 0;
    char quote = 0;
    size_t start = 0;
    for (size_t i = 0; i < raw_selectors.size(); ++i) {
        const char c = raw_selectors[i];
        if (quote != 0) {
            if (c == '\\' && i + 1 < raw_selectors.size()) {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '\'' || c == '"') {
            quote = c;
        } else if (c == '(') {
            ++paren;
        } else if (c == ')' && paren > 0) {
            --paren;
        } else if (c == '[') {
            ++bracket;
        } else if (c == ']' && bracket > 0) {
            --bracket;
        } else if (c == ',' && paren == 0 && bracket == 0) {
            process_single_selector(raw_selectors.substr(start, i - start));
            start = i + 1;
        }
    }
    if (start < raw_selectors.size()) {
        process_single_selector(raw_selectors.substr(start));
    }
}

} // namespace

std::string ascii_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(common::ascii_tolower(c)));
    }
    return out;
}

std::string normalize_ws(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    bool in_space = true;
    for (unsigned char c : s) {
        if (common::ascii_isspace(c)) {
            if (!in_space) {
                out.push_back(' ');
                in_space = true;
            }
        } else {
            out.push_back(static_cast<char>(c));
            in_space = false;
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

void extract_declarations_from_list(
    const lxb_css_rule_declaration_list_t *list,
    std::vector<CssDeclaration> &out) {
    if (list == nullptr) {
        return;
    }
    for (const lxb_css_rule_t *r = list->first; r != nullptr; r = r->next) {
        if (r->type != LXB_CSS_RULE_DECLARATION) {
            continue;
        }
        const auto *decl = lxb_css_rule_declaration(r);

        std::string name;
        if (lxb_css_rule_declaration_serialize_name(decl, append_str_cb, &name) != LXB_STATUS_OK) {
            continue;
        }
        std::string full;
        if (lxb_css_rule_declaration_serialize(decl, append_str_cb, &full) != LXB_STATUS_OK) {
            continue;
        }

        name = ascii_lower(normalize_ws(name));
        if (name.empty()) {
            continue;
        }

        std::string value;
        const size_t colon = full.find(':');
        if (colon != std::string::npos) {
            value = normalize_ws(std::string_view(full).substr(colon + 1));
        }
        bool important = false;
        constexpr std::string_view kImportant = "!important";
        if (value.size() >= kImportant.size()) {
            std::string_view tail(value.data() + value.size() - kImportant.size(), kImportant.size());
            if (iequals(tail, kImportant)) {
                important = true;
                value.resize(value.size() - kImportant.size());
                value = normalize_ws(value);
            }
        }

        if (!value.empty()) {
            out.push_back(CssDeclaration{std::move(name), std::move(value), important});
        }
    }
}

void walk_rule(
    lxb_css_parser_t *parser,
    const lxb_css_rule_t *rule,
    std::string_view at_scope,
    size_t depth,
    std::unordered_map<std::string, std::vector<CssDeclaration>> &out_class_decls) {
    constexpr size_t kMaxCssNestingDepth = 32;
    if (depth > kMaxCssNestingDepth) {
        return;
    }
    for (const lxb_css_rule_t *cur = rule; cur != nullptr; cur = cur->next) {
        switch (cur->type) {
            case LXB_CSS_RULE_LIST: {
                const auto *list = lxb_css_rule_list(cur);
                walk_rule(parser, list->first, at_scope, depth, out_class_decls);
                break;
            }
            case LXB_CSS_RULE_STYLE: {
                const auto *style = lxb_css_rule_style(cur);
                if (style->selector != nullptr && style->declarations != nullptr) {
                    std::vector<SubjectTarget> targets;
                    collect_subject_targets(style->selector, targets);
                    if (!targets.empty()) {
                        std::vector<CssDeclaration> decls;
                        extract_declarations_from_list(style->declarations, decls);
                        attribute_declarations(targets, decls, at_scope, out_class_decls);
                    }
                }
                break;
            }
            case LXB_CSS_RULE_BAD_STYLE: {
                const auto *bad = lxb_css_rule_bad_style(cur);
                if (bad->selectors.data != nullptr && bad->selectors.length > 0 &&
                    bad->declarations != nullptr) {
                    std::vector<SubjectTarget> targets;
                    collect_bad_style_pseudo_element_targets(
                        std::string_view(reinterpret_cast<const char *>(bad->selectors.data),
                                         bad->selectors.length),
                        targets);
                    if (!targets.empty()) {
                        std::vector<CssDeclaration> decls;
                        extract_declarations_from_list(bad->declarations, decls);
                        attribute_declarations(targets, decls, at_scope, out_class_decls);
                    }
                }
                break;
            }
            case LXB_CSS_RULE_AT_RULE: {
                if (parser == nullptr || depth >= kMaxAtRuleDepth) {
                    break;
                }
                const auto *at = lxb_css_rule_at(cur);
                std::string_view block;
                std::string next_scope(at_scope);
                bool should_recurse = false;

                if (at->type == LXB_CSS_AT_RULE__UNDEF && at->u.undef != nullptr &&
                    at->u.undef->type == LXB_CSS_AT_RULE_MEDIA &&
                    at->u.undef->block.data != nullptr && at->u.undef->block.length > 0) {
                    block = std::string_view(
                        reinterpret_cast<const char *>(at->u.undef->block.data),
                        at->u.undef->block.length);
                    next_scope = "@media";
                    should_recurse = true;
                } else if (at->type == LXB_CSS_AT_RULE__CUSTOM && at->u.custom != nullptr &&
                           at->u.custom->name.data != nullptr &&
                           at->u.custom->block.data != nullptr && at->u.custom->block.length > 0) {
                    const std::string name = ascii_lower(std::string_view(
                        reinterpret_cast<const char *>(at->u.custom->name.data),
                        at->u.custom->name.length));
                    if (name == "layer" || name == "supports" || name == "scope") {
                        block = std::string_view(
                            reinterpret_cast<const char *>(at->u.custom->block.data),
                            at->u.custom->block.length);
                        should_recurse = true;
                    } else if (name == "container") {
                        block = std::string_view(
                            reinterpret_cast<const char *>(at->u.custom->block.data),
                            at->u.custom->block.length);
                        next_scope = "@container";
                        should_recurse = true;
                    }
                }

                if (should_recurse) {
                    const std::string_view inner = unwrap_at_rule_block(block);
                    if (!inner.empty()) {
                        lxb_css_stylesheet_t *inner_sst = lxb_css_stylesheet_parse(
                            parser,
                            reinterpret_cast<const lxb_char_t *>(inner.data()),
                            inner.size());
                        if (inner_sst != nullptr) {
                            walk_rule(parser, inner_sst->root, next_scope, depth + 1, out_class_decls);
                            lxb_css_stylesheet_destroy(inner_sst, true);
                        }
                    }
                }
                break;
            }
            default:
                break;
        }
    }
}

} // namespace eidos::css::detail
