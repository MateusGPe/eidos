#include "eval/robust_locator.hpp"
#include "common/html_tags.hpp"
#include "eval/anchor_locator.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <tuple>
#include <utility>

namespace eidos::eval {
namespace {

constexpr std::array<std::string_view, 10> kStableLocatorAttrs = {
    "data-testid", "data-test", "data-qa", "itemprop", "itemtype",
    "aria-label", "role", "name", "data-component", "data-widget"
};

bool is_stable_locator_attr(std::string_view name) noexcept {
    for (std::string_view a : kStableLocatorAttrs) {
        if (name == a) return true;
    }
    return false;
}

bool looks_ephemeral_id(std::string_view id) noexcept {
    if (id.empty() || id.size() > 64) return true;
    size_t digits = 0;
    for (char c : id) {
        if (c >= '0' && c <= '9') ++digits;
    }
    return digits * 2 > id.size() && digits >= 6;
}

std::string collect_direct_or_heading_text(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner) {
    for (uint32_t c = dom.nodes[node_idx].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        const FlatNode &fn = dom.nodes[c];
        if (fn.kind == FlatNodeKind::ELEMENT &&
            common::is_heading_tag(interner.resolve(fn.tag_id))) {
            std::string txt;
            for (uint32_t gc = fn.first_child_idx; gc != EIDOS_NO_NODE; gc = dom.nodes[gc].next_sibling_idx) {
                if (dom.nodes[gc].kind == FlatNodeKind::TEXT) {
                    if (!txt.empty()) txt.push_back(' ');
                    txt.append(dom.text_view(dom.nodes[gc]));
                }
            }
            if (!txt.empty() && txt.size() <= 80) return txt;
        }
    }
    return {};
}

bool node_matches_robust_locator(
    const RobustLocatorCandidate &loc,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner) {
    const FlatNode &fn = dom.nodes[node_idx];
    if (fn.kind != FlatNodeKind::ELEMENT) return false;
    if (!loc.tag_name.empty() && interner.resolve(fn.tag_id) != loc.tag_name) {
        return false;
    }
    if (!loc.required_id.empty() &&
        find_attr_value(dom, node_idx, interner, "id") != loc.required_id) {
        return false;
    }
    for (const auto &[k, v] : loc.stable_attrs) {
        if (!has_attr(dom, node_idx, interner, k) ||
            find_attr_value(dom, node_idx, interner, k) != v) {
            return false;
        }
    }
    for (const auto &cls : loc.required_classes) {
        bool found = false;
        for (uint16_t i = 0; i < fn.class_span_len; ++i) {
            if (interner.resolve(dom.class_token_ids[fn.class_span_offset + i]) == cls) {
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    if (!loc.landmark_text.empty()) {
        if (collect_direct_or_heading_text(dom, node_idx, interner) != loc.landmark_text) {
            return false;
        }
    }
    if (loc.nth_of_type > 0 && fn.parent_idx != EIDOS_NO_NODE) {
        int32_t idx = 0;
        const uint32_t target_tag = fn.tag_id;
        for (uint32_t c = dom.nodes[fn.parent_idx].first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT && dom.nodes[c].tag_id == target_tag) {
                ++idx;
                if (c == node_idx) break;
            }
        }
        if (idx != loc.nth_of_type) return false;
    }
    return true;
}

uint32_t count_matches_in_dom(
    const RobustLocatorCandidate &loc,
    const FlatDom &dom,
    const StringInterner &interner) {
    uint32_t count = 0;
    for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
        if (node_matches_robust_locator(loc, dom, u, interner)) {
            ++count;
        }
    }
    return count;
}

std::string locator_lexical_key(const RobustLocatorCandidate &loc) {
    std::string k = loc.tag_name + "#" + loc.required_id;
    for (const auto &c : loc.required_classes) {
        k += "." + c;
    }
    for (const auto &[ak, av] : loc.stable_attrs) {
        k += "[" + ak + "=" + av + "]";
    }
    if (!loc.landmark_text.empty()) {
        k += "@" + loc.landmark_text;
    }
    return k;
}

} // namespace

std::vector<RobustLocatorCandidate> synthesize_robust_locators(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &cand,
    bool ignore_hashed_classes) {
    std::vector<RobustLocatorCandidate> out;
    if (doms.empty() || cand.container_node_per_doc.empty()) {
        return out;
    }

    size_t ref_doc = 0;
    uint32_t ref_node = EIDOS_NO_NODE;
    for (size_t d = 0; d < cand.container_node_per_doc.size() && d < doms.size(); ++d) {
        if (cand.container_node_per_doc[d] != EIDOS_NO_NODE) {
            ref_doc = d;
            ref_node = cand.container_node_per_doc[d];
            break;
        }
    }
    if (ref_node == EIDOS_NO_NODE || ref_node >= doms[ref_doc].nodes.size()) {
        return out;
    }

    const FlatDom &rdom = doms[ref_doc];
    const FlatNode &rfn = rdom.nodes[ref_node];
    const std::string tag(interner.resolve(rfn.tag_id));

    std::vector<RobustLocatorCandidate> raw;

    // 1. Unique ID (tag-agnostic Robula+ root)
    const std::string_view id_val = find_attr_value(rdom, ref_node, interner, "id");
    if (!id_val.empty() && !looks_ephemeral_id(id_val)) {
        RobustLocatorCandidate loc;
        loc.required_id = std::string(id_val);
        loc.specificity_score = 100;
        raw.push_back(std::move(loc));
    }

    // 2. Stable semantic attributes (both tag-agnostic and tag-scoped)
    std::vector<std::pair<std::string, std::string>> stable_attrs;
    for (uint16_t i = 0; i < rfn.attr_span_len; ++i) {
        const FlatAttr &fa = rdom.attrs[rfn.attr_span_offset + i];
        const std::string_view aname = interner.resolve(fa.name_id);
        const std::string_view aval = rdom.attr_value_view(fa);
        if (!aval.empty() && is_stable_locator_attr(aname)) {
            stable_attrs.emplace_back(std::string(aname), std::string(aval));
        }
    }
    for (const auto &[ak, av] : stable_attrs) {
        RobustLocatorCandidate tag_agnostic;
        tag_agnostic.stable_attrs.emplace_back(ak, av);
        tag_agnostic.specificity_score = 90;
        raw.push_back(std::move(tag_agnostic));

        RobustLocatorCandidate tag_scoped;
        tag_scoped.tag_name = tag;
        tag_scoped.stable_attrs.emplace_back(ak, av);
        tag_scoped.specificity_score = 85;
        raw.push_back(std::move(tag_scoped));
    }

    // 3. Clean classes (tag-scoped & tag-agnostic)
    std::vector<std::string> clean_classes;
    for (uint16_t i = 0; i < rfn.class_span_len; ++i) {
        const std::string_view cls = interner.resolve(rdom.class_token_ids[rfn.class_span_offset + i]);
        if (cls.empty()) continue;
        if (ignore_hashed_classes && is_hashed_class(cls)) continue;
        clean_classes.emplace_back(cls);
    }
    if (!clean_classes.empty()) {
        RobustLocatorCandidate cls_loc;
        cls_loc.tag_name = tag;
        cls_loc.required_classes = clean_classes;
        cls_loc.specificity_score = 70;
        raw.push_back(std::move(cls_loc));

        RobustLocatorCandidate cls_only;
        cls_only.required_classes.push_back(clean_classes.front());
        cls_only.specificity_score = 60;
        raw.push_back(std::move(cls_only));
    }

    // 4. Montoto heading/text landmark
    const std::string heading_txt = collect_direct_or_heading_text(rdom, ref_node, interner);
    if (!heading_txt.empty()) {
        RobustLocatorCandidate lm_loc;
        lm_loc.tag_name = tag;
        lm_loc.landmark_text = heading_txt;
        lm_loc.specificity_score = 75;
        raw.push_back(std::move(lm_loc));
    }

    // Evaluate precision/recall across training docs and rank deterministically
    struct Scored {
        RobustLocatorCandidate loc;
        uint32_t hits = 0;
        uint32_t false_pos = 0;
        std::string key;
    };
    std::vector<Scored> scored;
    for (auto &c : raw) {
        uint32_t hits = 0;
        uint32_t fp = 0;
        for (size_t d = 0; d < cand.container_node_per_doc.size() && d < doms.size(); ++d) {
            const uint32_t target = cand.container_node_per_doc[d];
            if (target == EIDOS_NO_NODE) continue;
            if (node_matches_robust_locator(c, doms[d], target, interner)) {
                ++hits;
                const uint32_t total = count_matches_in_dom(c, doms[d], interner);
                if (total > 1) fp += (total - 1);
            }
        }
        if (hits == 0) continue;
        std::string k = locator_lexical_key(c);
        scored.push_back(Scored{std::move(c), hits, fp, std::move(k)});
    }

    std::sort(scored.begin(), scored.end(), [](const Scored &a, const Scored &b) {
        return std::tie(b.hits, a.false_pos, b.loc.specificity_score, a.key) <
               std::tie(a.hits, b.false_pos, a.loc.specificity_score, b.key);
    });

    for (size_t i = 0; i < scored.size() && out.size() < 6; ++i) {
        if (i > 0 && scored[i].key == scored[i - 1].key) continue;
        out.push_back(std::move(scored[i].loc));
    }
    return out;
}

uint32_t locate_via_robust_locators(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner) {
    for (const auto &loc : model.container.robust_locators) {
        uint32_t first_match = EIDOS_NO_NODE;
        uint32_t match_count = 0;
        for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
            if (node_matches_robust_locator(loc, dom, u, interner)) {
                if (first_match == EIDOS_NO_NODE) first_match = u;
                ++match_count;
            }
        }
        if (match_count == 1) {
            return first_match;
        }
        if (first_match != EIDOS_NO_NODE) {
            return first_match;
        }
    }
    return EIDOS_NO_NODE;
}

} // namespace eidos::eval
