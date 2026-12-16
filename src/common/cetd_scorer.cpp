#include "common/cetd_scorer.hpp"
#include "common/html_tags.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

namespace eidos::common {
namespace {

bool is_ascii_punct(char c) noexcept {
    return c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?';
}

bool is_ascii_ws(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

void unlink_dom_node(FlatDom &dom, uint32_t target) noexcept {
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

std::vector<uint8_t> compute_cetd_boilerplate_mask(
    const FlatDom &dom,
    const StringInterner &interner) {
    const size_t n = dom.nodes.size();
    std::vector<uint8_t> mask(n, 0);
    if (n == 0) {
        return mask;
    }

    std::vector<uint32_t> char_cnt(n, 0);
    std::vector<uint32_t> tag_cnt(n, 0);
    std::vector<uint32_t> link_char_cnt(n, 0);
    std::vector<uint32_t> link_tag_cnt(n, 0);
    std::vector<uint32_t> punct_cnt(n, 0);

    // Bottom-up accumulation (FlatDom nodes are pre-order, so reverse order visits children first)
    for (size_t u = n; u-- > 0;) {
        const FlatNode &fn = dom.nodes[u];
        if (fn.kind == FlatNodeKind::TEXT) {
            const std::string_view txt = dom.text_view(fn);
            uint32_t chars = 0;
            uint32_t puncts = 0;
            for (char c : txt) {
                if (!is_ascii_ws(c)) ++chars;
                if (is_ascii_punct(c)) ++puncts;
            }
            char_cnt[u] = chars;
            punct_cnt[u] = puncts;
            continue;
        }
        if (fn.kind != FlatNodeKind::ELEMENT) {
            continue;
        }
        const std::string_view tag = interner.resolve(fn.tag_id);
        uint32_t cc = 0;
        uint32_t tc = 1;
        uint32_t lcc = 0;
        uint32_t ltc = 0;
        uint32_t pc = 0;
        for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
            cc += char_cnt[c];
            tc += tag_cnt[c];
            lcc += link_char_cnt[c];
            ltc += link_tag_cnt[c];
            pc += punct_cnt[c];
        }
        if (tag == "a") {
            lcc = cc;
            ltc += 1;
        }
        char_cnt[u] = cc;
        tag_cnt[u] = tc;
        link_char_cnt[u] = lcc;
        link_tag_cnt[u] = ltc;
        punct_cnt[u] = pc;
    }

    constexpr double kE = 2.718281828459045;
    std::vector<double> ctd(n, 0.0);
    double max_ctd = 0.0;

    for (size_t u = 0; u < n; ++u) {
        if (dom.nodes[u].kind != FlatNodeKind::ELEMENT || char_cnt[u] == 0) {
            continue;
        }
        const double cc = static_cast<double>(char_cnt[u]);
        const double tc = static_cast<double>(std::max<uint32_t>(1, tag_cnt[u]));
        const double lcc = static_cast<double>(std::max<uint32_t>(1, link_char_cnt[u]));
        const double ltc = static_cast<double>(std::max<uint32_t>(1, link_tag_cnt[u]));
        const double val = (cc / tc) * std::log((cc * tc) / (lcc * ltc) + kE);
        ctd[u] = val;
        if (char_cnt[u] >= 40) {
            max_ctd = std::max(max_ctd, val);
        }
    }

    for (size_t u = 0; u < n; ++u) {
        const FlatNode &fn = dom.nodes[u];
        if (fn.kind != FlatNodeKind::ELEMENT) {
            continue;
        }
        const std::string_view tag = interner.resolve(fn.tag_id);
        if (tag == "html" || tag == "body" || tag == "head" || tag == "main" || tag == "article") {
            continue;
        }
        if (char_cnt[u] == 0) {
            continue;
        }
        const double link_ratio = static_cast<double>(link_char_cnt[u]) / static_cast<double>(char_cnt[u]);
        const bool link_farm = (link_ratio >= 0.65 && punct_cnt[u] <= 2 && link_tag_cnt[u] >= 2);
        const bool low_ctd = (max_ctd > 0.0 && ctd[u] < 0.15 * max_ctd && link_tag_cnt[u] >= 2 && punct_cnt[u] == 0);
        if (link_farm || low_ctd) {
            mask[u] = 1;
        }
    }

    // Propagate boilerplate flag downward so descendants are also masked
    for (size_t u = 0; u < n; ++u) {
        const uint32_t p = dom.nodes[u].parent_idx;
        if (p != EIDOS_NO_NODE && p < n && mask[p]) {
            mask[u] = 1;
        }
    }
    return mask;
}

void prune_cetd_boilerplate(FlatDom &dom, const StringInterner &interner) {
    const std::vector<uint8_t> mask = compute_cetd_boilerplate_mask(dom, interner);
    std::vector<uint32_t> top_boilerplate;
    for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
        if (!mask[u] || dom.nodes[u].kind != FlatNodeKind::ELEMENT) {
            continue;
        }
        const uint32_t p = dom.nodes[u].parent_idx;
        if (p == EIDOS_NO_NODE || !mask[p]) {
            top_boilerplate.push_back(u);
        }
    }
    for (uint32_t u : top_boilerplate) {
        unlink_dom_node(dom, u);
    }
    for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
        if (mask[u]) {
            dom.nodes[u].kind = FlatNodeKind::TEXT;
            dom.nodes[u].tag_id = 0;
            dom.nodes[u].text_len = 0;
            dom.nodes[u].first_child_idx = EIDOS_NO_NODE;
        }
    }
}

} // namespace eidos::common
