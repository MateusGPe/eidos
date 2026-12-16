#include "css_parser.hpp"
#include "common/portability.hpp"
#include "css/css_rule_walker.hpp"
#include "css/css_value_norm.hpp"

#include <lexbor/css/css.h>

#include <algorithm>
#include <unordered_set>

namespace eidos::css::detail {

namespace {

bool iequals(std::string_view a, std::string_view b) noexcept {
    return common::ascii_iequals(a, b);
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
