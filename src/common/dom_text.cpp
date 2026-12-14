#include "common/dom_text.hpp"

namespace eidos::common {

void append_subtree_text(const FlatDom &dom, uint32_t node_idx, std::string &out) {
    out.clear();
    if (node_idx >= dom.nodes.size()) {
        return;
    }
    const FlatNode &root = dom.nodes[node_idx];
    if (root.kind == FlatNodeKind::TEXT) {
        out.append(dom.text_view(root));
        return;
    }
    const uint32_t end_idx = node_idx + root.subtree_size;
    for (uint32_t i = node_idx; i < end_idx && i < dom.nodes.size(); ++i) {
        const FlatNode &n = dom.nodes[i];
        if (n.kind == FlatNodeKind::TEXT && n.text_len > 0) {
            if (!out.empty()) {
                out.push_back(' ');
            }
            out.append(dom.text_view(n));
        }
    }
}

void append_direct_text(const FlatDom &dom, uint32_t node_idx, std::string &out) {
    out.clear();
    if (node_idx >= dom.nodes.size()) {
        return;
    }
    for (uint32_t c = dom.nodes[node_idx].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        const FlatNode &ch = dom.nodes[c];
        if (ch.kind == FlatNodeKind::TEXT && ch.text_len > 0) {
            if (!out.empty()) {
                out.push_back(' ');
            }
            out.append(dom.text_view(ch));
        }
    }
}

} // namespace eidos::common
