#include "induction/exalg_trinity.hpp"
#include "common/html_tags.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <map>
#include <string_view>
#include <vector>

namespace eidos::induction {
namespace {

std::vector<uint64_t> compute_content_hashes(const FlatDom &dom) {
    const size_t n = dom.nodes.size();
    std::vector<uint64_t> ch(n, 0);
    for (size_t i = n; i-- > 0;) {
        const FlatNode &node = dom.nodes[i];
        uint64_t h = mix64(
            (static_cast<uint64_t>(node.kind) << 32) |
            static_cast<uint64_t>(node.tag_id));
        if (node.kind == FlatNodeKind::TEXT) {
            h = mix64(h ^ fnv1a_64(dom.text_view(node)));
        } else {
            for (uint16_t k = 0; k < node.class_span_len; ++k) {
                h = mix64(h ^ static_cast<uint64_t>(dom.class_token_ids[node.class_span_offset + k]));
            }
            for (uint16_t a = 0; a < node.attr_span_len; ++a) {
                const FlatAttr &fa = dom.attrs[node.attr_span_offset + a];
                h = mix64(h ^ static_cast<uint64_t>(fa.name_id) ^ fnv1a_64(dom.attr_value_view(fa)));
            }
            for (uint32_t c = node.first_child_idx;
                 c != EIDOS_NO_NODE;
                 c = dom.nodes[c].next_sibling_idx) {
                h = mix64(h ^ (ch[c] + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2)));
            }
        }
        ch[i] = (h == 0) ? 1ULL : h;
    }
    return ch;
}

void unlink_node(FlatDom &dom, uint32_t target) noexcept {
    const uint32_t parent = dom.nodes[target].parent_idx;
    if (parent == EIDOS_NO_NODE || parent >= dom.nodes.size()) {
        return;
    }
    uint32_t prev = EIDOS_NO_NODE;
    for (uint32_t c = dom.nodes[parent].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        if (c == target) {
            if (prev == EIDOS_NO_NODE) {
                dom.nodes[parent].first_child_idx = dom.nodes[c].next_sibling_idx;
            } else {
                dom.nodes[prev].next_sibling_idx = dom.nodes[c].next_sibling_idx;
            }
            dom.nodes[c].next_sibling_idx = EIDOS_NO_NODE;
            return;
        }
        prev = c;
    }
}

} // namespace

std::vector<FlatDom> exalg_trinity_prune_chrome(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner) {
    if (doms.size() < 2) {
        return doms;
    }

    const size_t D = doms.size();
    std::vector<std::vector<uint64_t>> doc_content_hashes(D);
    for (size_t d = 0; d < D; ++d) {
        doc_content_hashes[d] = compute_content_hashes(doms[d]);
    }

    // EXALG equivalence class: map content_hash -> doc presence vector
    std::map<uint64_t, std::vector<uint8_t>> content_doc_presence;
    for (size_t d = 0; d < D; ++d) {
        const FlatDom &dom = doms[d];
        for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
            const FlatNode &fn = dom.nodes[u];
            if (fn.kind != FlatNodeKind::ELEMENT) {
                continue;
            }
            const std::string_view tag = interner.resolve(fn.tag_id);
            if (tag == "html" || tag == "body" || tag == "head" || tag == "main") {
                continue;
            }
            auto &vec = content_doc_presence[doc_content_hashes[d][u]];
            if (vec.empty()) {
                vec.assign(D, 0);
            }
            vec[d] = 1;
        }
    }

    auto is_invariant_chrome = [&](uint64_t h) -> bool {
        auto it = content_doc_presence.find(h);
        if (it == content_doc_presence.end()) return false;
        for (uint8_t present : it->second) {
            if (!present) return false;
        }
        return true;
    };

    // Trinity pass: prune top-most invariant separator/chrome subtrees per document
    std::vector<FlatDom> out = doms;
    for (size_t d = 0; d < D; ++d) {
        FlatDom &dom = out[d];
        const auto &ch = doc_content_hashes[d];
        std::vector<uint32_t> to_unlink;
        for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
            const FlatNode &fn = dom.nodes[u];
            if (fn.kind != FlatNodeKind::ELEMENT || fn.subtree_size < 2) {
                continue;
            }
            if (!is_invariant_chrome(ch[u])) {
                continue;
            }
            // Skip if an ancestor is already marked invariant
            bool ancestor_invariant = false;
            for (uint32_t p = fn.parent_idx; p != EIDOS_NO_NODE; p = dom.nodes[p].parent_idx) {
                if (is_invariant_chrome(ch[p])) {
                    ancestor_invariant = true;
                    break;
                }
            }
            if (!ancestor_invariant) {
                to_unlink.push_back(u);
            }
        }
        std::vector<uint32_t> stack;
        auto neutralize_subtree = [&](uint32_t root) -> void {
            stack.clear();
            stack.push_back(root);
            while (!stack.empty()) {
                const uint32_t node = stack.back();
                stack.pop_back();
                for (uint32_t c = dom.nodes[node].first_child_idx;
                     c != EIDOS_NO_NODE;) {
                    const uint32_t nxt = dom.nodes[c].next_sibling_idx;
                    stack.push_back(c);
                    c = nxt;
                }
                dom.nodes[node].kind = FlatNodeKind::TEXT;
                dom.nodes[node].tag_id = 0;
                dom.nodes[node].text_len = 0;
                dom.nodes[node].first_child_idx = EIDOS_NO_NODE;
            }
        };
        for (uint32_t u : to_unlink) {
            unlink_node(dom, u);
            neutralize_subtree(u);
        }
    }
    return out;
}

} // namespace eidos::induction
