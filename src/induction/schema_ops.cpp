#include "induction/schema_ops.hpp"

#include "common/dom_text.hpp"
#include "fingerprint.hpp"

#include <algorithm>

namespace eidos::induction {
namespace {

std::vector<uint32_t> collect_schema_classes(const SchemaNode &s) {
    if (s.obs.observed_class_sets.empty()) {
        return {};
    }
    return s.obs.observed_class_sets.front();
}

bool classes_compatible_and_overlap(
    const SchemaNode &s,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed,
    int32_t &out_overlap) {
    out_overlap = 0;
    const auto s_cls = collect_schema_classes(s);
    const auto t_cls = collect_stable_classes(dom, node_idx, interner, ignore_hashed);
    if (s_cls.empty() || t_cls.empty()) {
        return true;
    }
    for (uint32_t sc : s_cls) {
        if (std::find(t_cls.begin(), t_cls.end(), sc) != t_cls.end()) {
            out_overlap += 1;
        }
    }
    return out_overlap > 0;
}

bool has_element_children(const FlatDom &dom, uint32_t node_idx) noexcept {
    for (uint32_t c = dom.nodes[node_idx].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
            return true;
        }
    }
    return false;
}

} // namespace

std::vector<uint32_t> collect_stable_classes(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed) {
    std::vector<uint32_t> out;
    const FlatNode &fn = dom.nodes[node_idx];
    for (uint16_t i = 0; i < fn.class_span_len; ++i) {
        const uint32_t cid = dom.class_token_ids[fn.class_span_offset + i];
        const std::string_view tok = interner.resolve(cid);
        if (!tok.empty() && (!ignore_hashed || !is_hashed_class(tok))) {
            out.push_back(cid);
        }
    }
    return out;
}

bool nodes_can_align(
    const SchemaNode &s,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed,
    int32_t &out_overlap) {
    if (s.is_virtual_record) {
        out_overlap = 0;
        return false;
    }
    if (s.tag_id != dom.nodes[node_idx].tag_id) {
        out_overlap = 0;
        return false;
    }
    return classes_compatible_and_overlap(s, dom, node_idx, interner, ignore_hashed, out_overlap);
}

void record_observations(
    SchemaNode &s,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed) {
    s.obs.instance_hits += 1;

    const FlatNode &fn = dom.nodes[node_idx];
    if (!has_element_children(dom, node_idx)) {
        std::string txt = collect_subtree_text(dom, node_idx);
        if (!txt.empty()) {
            s.obs.observed_texts.push_back(std::move(txt));
        }
    } else {
        std::string txt;
        common::append_direct_text(dom, node_idx, txt);
        if (!txt.empty()) {
            s.obs.observed_texts.push_back(std::move(txt));
        }
    }

    s.obs.observed_class_sets.push_back(
        collect_stable_classes(dom, node_idx, interner, ignore_hashed));

    for (uint16_t a = 0; a < fn.attr_span_len; ++a) {
        const FlatAttr &fa = dom.attrs[fn.attr_span_offset + a];
        const std::string key(interner.resolve(fa.name_id));
        const std::string val(dom.attr_value_view(fa));
        s.obs.observed_attrs[key].push_back(val);
        s.obs.attr_presence_counts[key] += 1;
    }
}

bool is_semantic_attr_name(std::string_view name) noexcept {
    return name == "id" || name == "href" || name == "src" || name == "itemprop" ||
           name == "data-testid" || name == "aria-label" || name == "role" ||
           name == "name" || name == "datetime" || name == "content";
}

bool is_ascii_blank_sv(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\v') {
            return false;
        }
    }
    return true;
}

uint32_t maybe_unwrap(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool enable_unwrap) noexcept {
    return enable_unwrap ? unwrap_transparent(dom, node_idx, interner) : node_idx;
}

SchemaNode build_prototype_recursive(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool is_optional,
    bool enable_unwrap) {
    node_idx = maybe_unwrap(dom, node_idx, interner, enable_unwrap);
    const FlatNode &fn = dom.nodes[node_idx];
    SchemaNode s;
    s.tag_id = fn.tag_id;
    s.tag_name = std::string(interner.resolve(fn.tag_id));
    s.is_optional = is_optional;

    for (uint32_t c = fn.first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
            s.children.push_back(build_prototype_recursive(dom, c, interner, is_optional, enable_unwrap));
        }
    }
    return s;
}

bool prototype_children_compatible(const SchemaNode &a, const SchemaNode &b) {
    if (a.tag_id != b.tag_id) {
        return false;
    }
    const auto &ac = a.obs.observed_class_sets;
    const auto &bc = b.obs.observed_class_sets;
    if (!ac.empty() && !bc.empty() && !ac.front().empty() && !bc.front().empty()) {
        bool share = false;
        for (uint32_t ca : ac.front()) {
            for (uint32_t cb : bc.front()) {
                if (ca == cb) {
                    share = true;
                    break;
                }
            }
            if (share) break;
        }
        if (!share) {
            return false;
        }
    }
    return true;
}

} // namespace eidos::induction
