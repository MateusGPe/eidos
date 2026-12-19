#include "eval/anchor_locator.hpp"
#include "eval/robust_locator.hpp"

#include "ahocorasick.hpp"
#include "common/html_tags.hpp"
#include "evaluator.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <vector>

namespace eidos::eval {
namespace {

int32_t compute_element_sibling_index(const FlatDom &dom, uint32_t node_idx) noexcept {
    const uint32_t parent = dom.nodes[node_idx].parent_idx;
    if (parent == EIDOS_NO_NODE) {
        return 0;
    }
    int32_t idx = 0;
    for (uint32_t c = dom.nodes[parent].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
            if (c == node_idx) {
                return idx;
            }
            ++idx;
        }
    }
    return 0;
}

bool node_has_all_classes(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    const std::vector<std::string> &req_classes) {
    if (req_classes.empty()) {
        return true;
    }
    const FlatNode &fn = dom.nodes[node_idx];
    for (const std::string &req : req_classes) {
        bool found = false;
        for (uint16_t i = 0; i < fn.class_span_len; ++i) {
            if (interner.resolve(dom.class_token_ids[fn.class_span_offset + i]) == req) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

bool matches_anchor_step(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    const AnchorStep &step) {
    const FlatNode &fn = dom.nodes[node_idx];
    if (fn.kind != FlatNodeKind::ELEMENT) {
        return false;
    }
    if (interner.resolve(fn.tag_id) != step.tag_name) {
        return false;
    }
    if (!step.required_id.empty()) {
        if (find_attr_value(dom, node_idx, interner, "id") != step.required_id) {
            return false;
        }
    }
    return node_has_all_classes(dom, node_idx, interner, step.required_classes);
}

uint32_t find_html_or_root(const FlatDom &dom, const StringInterner &interner) noexcept {
    const uint32_t html_id = interner.find("html");
    if (html_id != 0) {
        for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
            if (dom.nodes[i].kind == FlatNodeKind::ELEMENT && dom.nodes[i].tag_id == html_id) {
                return i;
            }
        }
    }
    return dom.nodes.empty() ? EIDOS_NO_NODE : 0;
}

uint32_t find_body_or_root(const FlatDom &dom, const StringInterner &interner) noexcept {
    const uint32_t body_id = interner.find("body");
    if (body_id != 0) {
        for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
            if (dom.nodes[i].kind == FlatNodeKind::ELEMENT && dom.nodes[i].tag_id == body_id) {
                return i;
            }
        }
    }
    return dom.nodes.empty() ? EIDOS_NO_NODE : 0;
}

size_t count_matching_records_in_container(
    const CompiledModel &model,
    const FlatDom &dom,
    uint32_t container_idx,
    const StringInterner &interner) {
    size_t count = 0;
    if (model.stride == 1 && !model.record_schema.is_virtual_record) {
        for (uint32_t c = dom.nodes[container_idx].first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT &&
                node_matches_schema_anchor(model.record_schema, dom, c, interner)) {
                ++count;
            }
        }
        return count;
    }
    if (model.record_schema.is_virtual_record) {
        std::vector<uint32_t> children;
        for (uint32_t c = dom.nodes[container_idx].first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                children.push_back(c);
            }
        }
        const size_t k = model.record_schema.children.size();
        size_t pos = 0;
        while (pos + k <= children.size()) {
            bool all_ok = true;
            for (size_t j = 0; j < k; ++j) {
                if (!node_matches_schema_anchor(
                        model.record_schema.children[j], dom, children[pos + j], interner)) {
                    all_ok = false;
                    break;
                }
            }
            if (all_ok) {
                ++count;
                pos += k;
            } else {
                ++pos;
            }
        }
    }
    return count;
}

} // namespace

std::string_view find_attr_value(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    std::string_view attr_name) noexcept {
    const FlatNode &fn = dom.nodes[node_idx];
    for (uint16_t i = 0; i < fn.attr_span_len; ++i) {
        const FlatAttr &fa = dom.attrs[fn.attr_span_offset + i];
        if (interner.resolve(fa.name_id) == attr_name) {
            return dom.attr_value_view(fa);
        }
    }
    return {};
}

bool has_attr(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    std::string_view attr_name) noexcept {
    const FlatNode &fn = dom.nodes[node_idx];
    for (uint16_t i = 0; i < fn.attr_span_len; ++i) {
        if (interner.resolve(dom.attrs[fn.attr_span_offset + i].name_id) == attr_name) {
            return true;
        }
    }
    return false;
}

bool node_matches_schema_anchor(
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner) {
    const FlatNode &fn = dom.nodes[node_idx];
    if (fn.kind != FlatNodeKind::ELEMENT) {
        return false;
    }
    if (interner.resolve(fn.tag_id) != schema.tag_name) {
        return false;
    }
    return node_has_all_classes(dom, node_idx, interner, schema.static_classes);
}

ContainerLocateResult locate_container_detailed(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner) {
    ContainerLocateResult res;
    res.anchor_step_count = static_cast<uint32_t>(model.container.anchor_path.size());
    if (dom.nodes.empty()) {
        return res;
    }
    const bool has_landmark = model.enable_landmark_anchoring && model.container.landmark.valid;
    if (model.is_doc_root_fallback && model.container.anchor_path.size() <= 1 && !has_landmark) {
        res.container_idx = (model.enable_iterative_full_page || model.container.tag_name == "html")
            ? find_html_or_root(dom, interner)
            : find_body_or_root(dom, interner);
        res.matched_via_anchor = (res.container_idx != EIDOS_NO_NODE);
        return res;
    }

    // 1. Try exact relative anchor path starting from <body> or root
    const uint32_t start_node = find_body_or_root(dom, interner);
    if (start_node != EIDOS_NO_NODE && !model.container.anchor_path.empty()) {
        uint32_t cur = start_node;
        size_t start_step = 0;
        if (interner.resolve(dom.nodes[cur].tag_id) == model.container.anchor_path[0].tag_name) {
            start_step = 1;
        }
        bool ok = true;
        for (size_t s = start_step; s < model.container.anchor_path.size(); ++s) {
            const AnchorStep &step = model.container.anchor_path[s];
            std::vector<uint32_t> candidates;
            for (uint32_t c = dom.nodes[cur].first_child_idx;
                 c != EIDOS_NO_NODE;
                 c = dom.nodes[c].next_sibling_idx) {
                if (matches_anchor_step(dom, c, interner, step)) {
                    candidates.push_back(c);
                }
            }
            if (candidates.empty()) {
                ok = false;
                res.broken_anchor_step = static_cast<int32_t>(s);
                break;
            }
            if (candidates.size() == 1 || step.sibling_index_fallback < 0) {
                cur = candidates.front();
            } else {
                uint32_t chosen = candidates.front();
                for (uint32_t cand_idx : candidates) {
                    if (compute_element_sibling_index(dom, cand_idx) == step.sibling_index_fallback) {
                        chosen = cand_idx;
                        break;
                    }
                }
                cur = chosen;
            }
        }
        if (ok && (model.is_doc_root_fallback ||
                   count_matching_records_in_container(model, dom, cur, interner) > 0)) {
            res.container_idx = cur;
            res.matched_via_anchor = true;
            return res;
        }
        if (ok && res.broken_anchor_step < 0 && !model.container.anchor_path.empty()) {
            res.broken_anchor_step = static_cast<int32_t>(model.container.anchor_path.size() - 1);
        }
    }

    // 1b. Bottom-up Landmark Anchoring + Aho-Corasick on text_arena
    if (model.enable_landmark_anchoring && model.container.landmark.valid) {
        const LandmarkAnchor &lm = model.container.landmark;
        const std::string &pat = !lm.text.empty() ? lm.text : lm.attr_value;
        if (!pat.empty() && !dom.text_arena.empty()) {
            AhoCorasick ac;
            ac.AddPattern(pat);
            ac.Compile();
            AhoCorasick::MatchList matches;
            if (ac.Find(dom.text_arena, matches)) {
                auto is_offset_in = [](uint32_t off, uint32_t len, size_t m_start, size_t m_len) noexcept {
                    return m_start >= off && (m_start + m_len) <= static_cast<size_t>(off) + len;
                };
                std::vector<uint32_t> cand_landmarks;
                for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
                    const FlatNode &fn = dom.nodes[u];
                    if (fn.kind != FlatNodeKind::ELEMENT) continue;
                    if (interner.resolve(fn.tag_id) != lm.tag_name) continue;
                    if (!lm.required_id.empty() &&
                        find_attr_value(dom, u, interner, "id") != lm.required_id) {
                        continue;
                    }
                    if (!lm.attr_name.empty() &&
                        find_attr_value(dom, u, interner, lm.attr_name) != lm.attr_value) {
                        continue;
                    }
                    bool hit = false;
                    if (!lm.text.empty()) {
                        for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE && !hit; c = dom.nodes[c].next_sibling_idx) {
                            const FlatNode &tn = dom.nodes[c];
                            if (tn.kind == FlatNodeKind::TEXT && tn.text_len > 0) {
                                for (const auto &m : matches) {
                                    if (is_offset_in(tn.text_offset, tn.text_len, m.start, m.length)) {
                                        hit = true;
                                        break;
                                    }
                                }
                            }
                        }
                    } else {
                        for (uint16_t a = 0; a < fn.attr_span_len && !hit; ++a) {
                            const FlatAttr &fa = dom.attrs[fn.attr_span_offset + a];
                            if (interner.resolve(fa.name_id) == lm.attr_name) {
                                for (const auto &m : matches) {
                                    if (is_offset_in(fa.value_offset, fa.value_len, m.start, m.length)) {
                                        hit = true;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    if (hit) {
                        cand_landmarks.push_back(u);
                    }
                }

                for (uint32_t lm_node : cand_landmarks) {
                    uint32_t lca = lm_node;
                    bool up_ok = true;
                    for (uint32_t step = 0; step < lm.lca_up_steps; ++step) {
                        lca = dom.nodes[lca].parent_idx;
                        if (lca == EIDOS_NO_NODE) {
                            up_ok = false;
                            break;
                        }
                    }
                    if (!up_ok) continue;

                    uint32_t cur = lca;
                    bool down_ok = true;
                    for (const std::string &dtag : lm.down_tags) {
                        uint32_t next_child = EIDOS_NO_NODE;
                        for (uint32_t c = dom.nodes[cur].first_child_idx;
                             c != EIDOS_NO_NODE;
                             c = dom.nodes[c].next_sibling_idx) {
                            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT &&
                                interner.resolve(dom.nodes[c].tag_id) == dtag) {
                                next_child = c;
                                break;
                            }
                        }
                        if (next_child == EIDOS_NO_NODE) {
                            down_ok = false;
                            break;
                        }
                        cur = next_child;
                    }
                    if (down_ok && count_matching_records_in_container(model, dom, cur, interner) > 0) {
                        res.container_idx = cur;
                        res.matched_via_anchor = true;
                        return res;
                    }
                }
            }
        }
    }

    // 2. Resilient fallback: scan DOM for container matching tag + static_classes
    //    and containing the most matching record instances.
    uint32_t best_container = EIDOS_NO_NODE;
    size_t best_records = 0;
    for (uint32_t u = 0; u < dom.nodes.size(); ++u) {
        const FlatNode &fn = dom.nodes[u];
        if (fn.kind != FlatNodeKind::ELEMENT) {
            continue;
        }
        if (interner.resolve(fn.tag_id) != model.container.tag_name) {
            continue;
        }
        if (!node_has_all_classes(dom, u, interner, model.container.static_classes)) {
            continue;
        }
        const size_t rec_cnt = count_matching_records_in_container(model, dom, u, interner);
        if (rec_cnt > best_records) {
            best_records = rec_cnt;
            best_container = u;
        }
    }
    if (best_container == EIDOS_NO_NODE && model.enable_robust_locators &&
        !model.container.robust_locators.empty()) {
        best_container = locate_via_robust_locators(model, dom, interner);
    }
    if (best_container == EIDOS_NO_NODE && model.is_doc_root_fallback) {
        best_container = (model.enable_iterative_full_page || model.container.tag_name == "html")
            ? find_html_or_root(dom, interner)
            : find_body_or_root(dom, interner);
    }
    res.container_idx = best_container;
    return res;
}

} // namespace eidos::eval

namespace eidos {

ContainerSpec build_container_spec(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &cand,
    bool ignore_hashed_classes,
    const CompiledContext &ctx) {
    ContainerSpec spec;
    if (doms.empty() || cand.container_node_per_doc.empty()) {
        return spec;
    }

    size_t ref_doc = 0;
    uint32_t ref_c = EIDOS_NO_NODE;
    for (size_t d = 0; d < cand.container_node_per_doc.size(); ++d) {
        if (cand.container_node_per_doc[d] != EIDOS_NO_NODE) {
            ref_doc = d;
            ref_c = cand.container_node_per_doc[d];
            break;
        }
    }
    if (ref_c == EIDOS_NO_NODE) {
        return spec;
    }

    const FlatDom &rdom = doms[ref_doc];
    spec.tag_name = std::string(interner.resolve(rdom.nodes[ref_c].tag_id));

    auto intersect_classes_across = [&](const std::vector<uint32_t> &nodes_per_doc,
                                        uint32_t ref_node,
                                        std::string_view expected_tag,
                                        bool filter_transient) {
        std::vector<std::string> classes;
        const FlatNode &rfn = rdom.nodes[ref_node];
        for (uint16_t i = 0; i < rfn.class_span_len; ++i) {
            const std::string_view tok = interner.resolve(rdom.class_token_ids[rfn.class_span_offset + i]);
            if (ignore_hashed_classes &&
                (is_hashed_class(tok) || ctx.hashed_class_matcher.matches(tok))) {
                continue;
            }
            if (filter_transient && ctx.transient_class_matcher.matches(tok)) continue;
            classes.emplace_back(tok);
        }
        for (size_t d = 0; d < nodes_per_doc.size() && d < doms.size(); ++d) {
            const uint32_t n_idx = nodes_per_doc[d];
            if (n_idx == EIDOS_NO_NODE || n_idx >= doms[d].nodes.size()) continue;
            if (interner.resolve(doms[d].nodes[n_idx].tag_id) != expected_tag) continue;
            std::erase_if(classes, [&](const std::string &cls) {
                const FlatNode &fn = doms[d].nodes[n_idx];
                for (uint16_t i = 0; i < fn.class_span_len; ++i) {
                    if (interner.resolve(doms[d].class_token_ids[fn.class_span_offset + i]) == cls) {
                        return false;
                    }
                }
                return true;
            });
        }
        return classes;
    };

    spec.static_classes = intersect_classes_across(
        cand.container_node_per_doc, ref_c, spec.tag_name, false);

    {
        const FlatNode &fn = rdom.nodes[ref_c];
        for (uint16_t i = 0; i < fn.attr_span_len; ++i) {
            const FlatAttr &fa = rdom.attrs[fn.attr_span_offset + i];
            const std::string key(interner.resolve(fa.name_id));
            const std::string val(rdom.attr_value_view(fa));
            bool all_same = true;
            for (size_t d = 0; d < cand.container_node_per_doc.size(); ++d) {
                const uint32_t c_idx = cand.container_node_per_doc[d];
                if (c_idx == EIDOS_NO_NODE) continue;
                if (!eval::has_attr(doms[d], c_idx, interner, key) ||
                    eval::find_attr_value(doms[d], c_idx, interner, key) != val) {
                    all_same = false;
                    break;
                }
            }
            if (all_same) {
                spec.static_attrs.emplace_back(key, val);
            }
        }
    }

    const uint32_t body_idx = eval::find_body_or_root(rdom, interner);
    std::vector<AnchorStep> reversed_path;
    std::vector<uint32_t> cur_per_doc = cand.container_node_per_doc;
    bool has_closer_id = false;
    for (uint32_t cur = ref_c; cur != EIDOS_NO_NODE; cur = rdom.nodes[cur].parent_idx) {
        AnchorStep step;
        step.tag_name = std::string(interner.resolve(rdom.nodes[cur].tag_id));
        step.sibling_index_fallback = eval::compute_element_sibling_index(rdom, cur);
        if (cur == ref_c) {
            step.required_classes = spec.static_classes;
        } else if (!((step.tag_name == "body" || step.tag_name == "html") && has_closer_id)) {
            step.required_classes = intersect_classes_across(
                cur_per_doc, cur, step.tag_name, true);
        }
        const std::string_view id_val = eval::find_attr_value(rdom, cur, interner, "id");
        if (!id_val.empty()) {
            step.required_id = std::string(id_val);
            has_closer_id = true;
        }
        reversed_path.push_back(std::move(step));
        if (cur == body_idx) {
            break;
        }
        for (size_t d = 0; d < cur_per_doc.size() && d < doms.size(); ++d) {
            const uint32_t n = cur_per_doc[d];
            if (n != EIDOS_NO_NODE && n < doms[d].nodes.size()) {
                cur_per_doc[d] = doms[d].nodes[n].parent_idx;
            }
        }
    }
    std::reverse(reversed_path.begin(), reversed_path.end());
    spec.anchor_path = std::move(reversed_path);

    auto try_extract_landmark = [&](uint32_t cand_node, uint32_t up_steps,
                                    std::vector<std::string> down_tags) -> bool {
        if (cand_node == EIDOS_NO_NODE || rdom.nodes[cand_node].kind != FlatNodeKind::ELEMENT) {
            return false;
        }
        const std::string_view tag = interner.resolve(rdom.nodes[cand_node].tag_id);
        const std::string_view id_v = eval::find_attr_value(rdom, cand_node, interner, "id");
        const std::string_view tid_v = eval::find_attr_value(rdom, cand_node, interner, "data-testid");
        const std::string_view aria_v = eval::find_attr_value(rdom, cand_node, interner, "aria-label");
        const bool is_heading = eidos::common::is_heading_tag(tag);
        std::string direct_txt;
        if (is_heading) {
            direct_txt = collect_subtree_text(rdom, cand_node);
        }
        if (id_v.empty() && tid_v.empty() && aria_v.empty() && (direct_txt.empty() || direct_txt.size() > 80)) {
            return false;
        }
        LandmarkAnchor lm;
        lm.valid = true;
        lm.tag_name = std::string(tag);
        lm.required_id = std::string(id_v);
        if (!tid_v.empty()) {
            lm.attr_name = "data-testid";
            lm.attr_value = std::string(tid_v);
        } else if (!aria_v.empty()) {
            lm.attr_name = "aria-label";
            lm.attr_value = std::string(aria_v);
        }
        if (!direct_txt.empty() && direct_txt.size() <= 80) {
            lm.text = std::move(direct_txt);
        }
        if (lm.text.empty() && lm.attr_value.empty()) {
            return false;
        }
        lm.lca_up_steps = up_steps;
        lm.down_tags = std::move(down_tags);
        spec.landmark = std::move(lm);
        return true;
    };

    std::vector<std::string> down_tags;
    uint32_t walk = ref_c;
    for (int depth = 0; depth < 4 && walk != EIDOS_NO_NODE; ++depth) {
        const uint32_t parent = rdom.nodes[walk].parent_idx;
        if (parent == EIDOS_NO_NODE) break;
        down_tags.push_back(std::string(interner.resolve(rdom.nodes[walk].tag_id)));
        std::vector<std::string> rev_down(down_tags.rbegin(), down_tags.rend());
        for (uint32_t sib = rdom.nodes[parent].first_child_idx;
             sib != EIDOS_NO_NODE && sib != walk;
             sib = rdom.nodes[sib].next_sibling_idx) {
            if (try_extract_landmark(sib, 1, rev_down)) {
                return spec;
            }
        }
        walk = parent;
    }
    return spec;
}

} // namespace eidos
