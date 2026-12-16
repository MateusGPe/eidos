#include "css_parser.hpp"
#include "common/portability.hpp"
#include "css/css_value_norm.hpp"

#include <lexbor/css/css.h>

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

bool iequals(std::string_view a, std::string_view b) noexcept {
    return common::ascii_iequals(a, b);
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

        // `full` is formatted as "<name>: <value>" or "<name>: <value> !important".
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
        // Walk combinator chain: the subject compound selector starts at the last
        // non-CLOSE combinator (or sl->first if there are no combinators).
        // Pseudo-elements (::before, ::after) always attach to the preceding compound selector.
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
        // Find start of rightmost compound segment (after last top-level combinator/whitespace).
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

void walk_rule(
    lxb_css_parser_t *parser,
    const lxb_css_rule_t *rule,
    std::string_view at_scope,
    size_t depth,
    std::unordered_map<std::string, std::vector<CssDeclaration>> &out_class_decls) {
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

struct LexborCssParserGuard {
    lxb_css_parser_t *parser = nullptr;

    LexborCssParserGuard() {
        parser = lxb_css_parser_create();
        if (parser != nullptr) {
            if (lxb_css_parser_init(parser, nullptr) != LXB_STATUS_OK) {
                lxb_css_parser_destroy(parser, true);
                parser = nullptr;
            }
        }
    }

    ~LexborCssParserGuard() {
        if (parser != nullptr) {
            lxb_css_parser_destroy(parser, true);
        }
    }

    LexborCssParserGuard(const LexborCssParserGuard &) = delete;
    LexborCssParserGuard &operator=(const LexborCssParserGuard &) = delete;
};

} // namespace

void canonicalize_declarations(std::vector<CssDeclaration> &decls) {
    if (decls.empty()) {
        return;
    }

    // Cascade-order deduplication: later declaration wins unless earlier was !important
    // and later is not !important.
    std::unordered_map<std::string, CssDeclaration> merged;
    merged.reserve(decls.size());
    for (auto &d : decls) {
        d.property = ascii_lower(normalize_ws(d.property));
        d.value = normalize_css_value(d.value);
        if (d.property.empty() || d.value.empty()) {
            continue;
        }
        auto it = merged.find(d.property);
        if (it == merged.end()) {
            merged.emplace(d.property, std::move(d));
        } else if (d.important || !it->second.important) {
            it->second = std::move(d);
        }
    }

    decls.clear();
    decls.reserve(merged.size());
    for (auto &[_, d] : merged) {
        decls.push_back(std::move(d));
    }
    strip_redundant_vendor_prefixes(decls);
    std::sort(decls.begin(), decls.end(), [](const CssDeclaration &a, const CssDeclaration &b) {
        return a.property < b.property;
    });
}

bool parse_stylesheet_classes(
    std::string_view css_text,
    std::unordered_map<std::string, std::vector<CssDeclaration>> &out_class_decls) {
    if (css_text.empty()) {
        return true;
    }
    LexborCssParserGuard guard;
    if (guard.parser == nullptr) {
        return false;
    }

    lxb_css_stylesheet_t *sst = lxb_css_stylesheet_parse(
        guard.parser,
        reinterpret_cast<const lxb_char_t *>(css_text.data()),
        css_text.size());
    if (sst == nullptr) {
        return false;
    }

    walk_rule(guard.parser, sst->root, "", 0, out_class_decls);
    lxb_css_stylesheet_destroy(sst, true);
    return true;
}

bool parse_inline_declarations(
    std::string_view style_attr,
    std::vector<CssDeclaration> &out_decls) {
    out_decls.clear();
    if (style_attr.empty()) {
        return true;
    }
    LexborCssParserGuard guard;
    if (guard.parser == nullptr) {
        return false;
    }

    lxb_css_memory_t *mem = lxb_css_memory_create();
    if (mem == nullptr) {
        return false;
    }
    if (lxb_css_memory_init(mem, 1024) != LXB_STATUS_OK) {
        lxb_css_memory_destroy(mem, true);
        return false;
    }

    lxb_css_rule_declaration_list_t *list = lxb_css_declaration_list_parse(
        guard.parser,
        mem,
        reinterpret_cast<const lxb_char_t *>(style_attr.data()),
        style_attr.size());
    if (list != nullptr) {
        extract_declarations_from_list(list, out_decls);
        canonicalize_declarations(out_decls);
    }

    lxb_css_memory_destroy(mem, true);
    return list != nullptr;
}

void parse_inline_declarations_batch(
    const std::vector<InlineStyleNode> &nodes,
    std::vector<std::vector<CssDeclaration>> &out_per_node) {
    out_per_node.assign(nodes.size(), {});
    if (nodes.empty()) {
        return;
    }
    LexborCssParserGuard guard;
    if (guard.parser == nullptr) {
        return;
    }
    lxb_css_memory_t *mem = lxb_css_memory_create();
    if (mem == nullptr) {
        return;
    }
    if (lxb_css_memory_init(mem, 1024) != LXB_STATUS_OK) {
        lxb_css_memory_destroy(mem, true);
        return;
    }

    for (size_t i = 0; i < nodes.size(); ++i) {
        const std::string_view attr = nodes[i].style_attr;
        if (attr.empty()) {
            continue;
        }
        lxb_css_memory_clean(mem);
        lxb_css_rule_declaration_list_t *list = lxb_css_declaration_list_parse(
            guard.parser,
            mem,
            reinterpret_cast<const lxb_char_t *>(attr.data()),
            attr.size());
        if (list != nullptr) {
            extract_declarations_from_list(list, out_per_node[i]);
            canonicalize_declarations(out_per_node[i]);
        }
    }

    lxb_css_memory_destroy(mem, true);
}

void extract_doc_css_sources(
    const Document &doc,
    bool include_inline_styles,
    std::vector<std::string> &out_style_blocks,
    std::vector<std::string> &out_stylesheet_hrefs,
    std::vector<InlineStyleNode> &out_inline_styles) {
    if (!doc.isValid()) {
        return;
    }
    lxq::NativeDocPtr ndoc = doc.getNativeDoc();
    lxq::NativeNodePtr root = doc.getNativeRoot();
    if (ndoc == nullptr || root == nullptr) {
        return;
    }

    struct Frame {
        lxq::NativeNodePtr node;
        std::string parent_tag;
        uint16_t depth;
    };
    std::vector<Frame> stack;
    stack.push_back(Frame{root, "", 0});

    auto collect_text = [&](lxq::NativeNodePtr parent) {
        std::string text;
        std::vector<lxq::NativeNodePtr> tstack;
        tstack.push_back(parent);
        while (!tstack.empty()) {
            lxq::NativeNodePtr cur = tstack.back();
            tstack.pop_back();
            const lxq::NodeType nt = lxq::dom::nodeType(cur);
            if (nt == lxq::NodeType::Text || nt == lxq::NodeType::CData) {
                text.append(lxq::dom::textData(cur));
            } else if (nt == lxq::NodeType::Element) {
                std::vector<lxq::NativeNodePtr> children;
                for (lxq::NativeNodePtr c = lxq::dom::firstChild(cur);
                     c != nullptr;
                     c = lxq::dom::nextSibling(c)) {
                    children.push_back(c);
                }
                for (auto it = children.rbegin(); it != children.rend(); ++it) {
                    tstack.push_back(*it);
                }
            }
        }
        return text;
    };

    while (!stack.empty()) {
        Frame f = std::move(stack.back());
        stack.pop_back();
        if (lxq::dom::nodeType(f.node) != lxq::NodeType::Element) {
            continue;
        }
        const std::string tag = ascii_lower(lxq::dom::localName(f.node));
        if (tag == "style") {
            std::string body = collect_text(f.node);
            if (!body.empty()) {
                out_style_blocks.push_back(std::move(body));
            }
            continue;
        }
        if (tag == "link") {
            std::string rel;
            std::string href;
            for (lxq::NativeAttrPtr attr = lxq::dom::firstAttr(f.node);
                 attr != nullptr;
                 attr = lxq::dom::nextAttr(attr)) {
                const std::string_view aname = lxq::dom::attrLocalName(attr);
                if (iequals(aname, "rel")) {
                    rel = lxq::dom::attrValue(attr, ndoc);
                } else if (iequals(aname, "href")) {
                    href = lxq::dom::attrValue(attr, ndoc);
                }
            }
            if (!href.empty() && !rel.empty()) {
                size_t pos = 0;
                bool is_stylesheet = false;
                while (pos < rel.size()) {
                    while (pos < rel.size() && common::ascii_isspace(static_cast<unsigned char>(rel[pos]))) {
                        ++pos;
                    }
                    const size_t start = pos;
                    while (pos < rel.size() && !common::ascii_isspace(static_cast<unsigned char>(rel[pos]))) {
                        ++pos;
                    }
                    if (pos > start && iequals(std::string_view(rel).substr(start, pos - start), "stylesheet")) {
                        is_stylesheet = true;
                        break;
                    }
                }
                if (is_stylesheet) {
                    out_stylesheet_hrefs.push_back(std::move(href));
                }
            }
        }
        if (include_inline_styles) {
            for (lxq::NativeAttrPtr attr = lxq::dom::firstAttr(f.node);
                 attr != nullptr;
                 attr = lxq::dom::nextAttr(attr)) {
                if (iequals(lxq::dom::attrLocalName(attr), "style")) {
                    std::string val = lxq::dom::attrValue(attr, ndoc);
                    if (!val.empty()) {
                        out_inline_styles.push_back(InlineStyleNode{
                            tag, f.parent_tag, f.depth, std::move(val)});
                    }
                    break;
                }
            }
        }

        std::vector<lxq::NativeNodePtr> children;
        for (lxq::NativeNodePtr c = lxq::dom::firstChild(f.node);
             c != nullptr;
             c = lxq::dom::nextSibling(c)) {
            if (lxq::dom::nodeType(c) == lxq::NodeType::Element) {
                children.push_back(c);
            }
        }
        const uint16_t next_depth = static_cast<uint16_t>(f.depth + 1);
        for (auto it = children.rbegin(); it != children.rend(); ++it) {
            stack.push_back(Frame{*it, tag, next_depth});
        }
    }
}

} // namespace eidos::css::detail
