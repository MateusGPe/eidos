#include "evaluator.hpp"
#include "ahocorasick.hpp"
#include "classifier.hpp"
#include "fingerprint.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <string_view>
#include <unordered_set>

namespace eidos {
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

std::string_view find_attr_value(const FlatDom &dom, uint32_t node_idx,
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

bool has_attr(const FlatDom &dom, uint32_t node_idx,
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

bool node_has_all_classes(const FlatDom &dom, uint32_t node_idx,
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

bool matches_anchor_step(const FlatDom &dom, uint32_t node_idx,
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

bool node_matches_schema_anchor(const SchemaNode &schema,
                                const FlatDom &dom, uint32_t node_idx,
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
    const CompiledModel &model, const FlatDom &dom,
    uint32_t container_idx, const StringInterner &interner) {
    std::vector<uint32_t> children;
    for (uint32_t c = dom.nodes[container_idx].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
            children.push_back(c);
        }
    }
    size_t count = 0;
    if (model.stride == 1 && !model.record_schema.is_virtual_record) {
        for (uint32_t ch : children) {
            if (node_matches_schema_anchor(model.record_schema, dom, ch, interner)) {
                ++count;
            }
        }
    } else if (model.record_schema.is_virtual_record) {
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

struct ContainerLocateResult {
    uint32_t container_idx = EIDOS_NO_NODE;
    bool matched_via_anchor = false;
    int32_t broken_anchor_step = -1;
    uint32_t anchor_step_count = 0;
};

ContainerLocateResult locate_container_detailed(const CompiledModel &model,
                                                const FlatDom &dom,
                                                const StringInterner &interner) {
    ContainerLocateResult res;
    res.anchor_step_count = static_cast<uint32_t>(model.container.anchor_path.size());
    if (dom.nodes.empty()) {
        return res;
    }
    if (model.is_doc_root_fallback) {
        res.container_idx = find_body_or_root(dom, interner);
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
        if (ok && count_matching_records_in_container(model, dom, cur, interner) > 0) {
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
    res.container_idx = best_container;
    return res;
}

void append_json_escaped(std::string &out, std::string_view s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (c < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out.append(buf, 6);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

void append_subtree_text(const FlatDom &dom, uint32_t node_idx, std::string &out) {
    out.clear();
    if (node_idx >= dom.nodes.size()) return;
    const FlatNode &root = dom.nodes[node_idx];
    if (root.kind == FlatNodeKind::TEXT) {
        out.append(dom.text_view(root));
        return;
    }
    const uint32_t end_idx = node_idx + root.subtree_size;
    for (uint32_t i = node_idx; i < end_idx && i < dom.nodes.size(); ++i) {
        const FlatNode &n = dom.nodes[i];
        if (n.kind == FlatNodeKind::TEXT && n.text_len > 0) {
            if (!out.empty()) out.push_back(' ');
            out.append(dom.text_view(n));
        }
    }
}

void append_direct_text(const FlatDom &dom, uint32_t node_idx, std::string &out) {
    out.clear();
    for (uint32_t c = dom.nodes[node_idx].first_child_idx;
         c != EIDOS_NO_NODE;
         c = dom.nodes[c].next_sibling_idx) {
        const FlatNode &ch = dom.nodes[c];
        if (ch.kind == FlatNodeKind::TEXT && ch.text_len > 0) {
            if (!out.empty()) out.push_back(' ');
            out.append(dom.text_view(ch));
        }
    }
}

bool is_single_text_repeating_node(const SchemaNode &s) noexcept {
    return s.text_slot_id >= 0 &&
           s.class_slot_id < 0 &&
           s.dynamic_attrs.empty() &&
           s.children.empty();
}

bool is_single_attr_repeating_node(const SchemaNode &s) noexcept {
    return s.text_slot_id < 0 &&
           s.class_slot_id < 0 &&
           s.dynamic_attrs.size() == 1 &&
           s.children.empty();
}

std::string derive_repeating_array_key(const CompiledModel &model,
                                       const SchemaNode &s,
                                       const SchemaNode &parent) {
    if (s.text_slot_id >= 0) {
        return model.slots[static_cast<size_t>(s.text_slot_id)].name;
    }
    if (s.dynamic_attrs.size() == 1) {
        return model.slots[static_cast<size_t>(s.dynamic_attrs[0].second)].name;
    }
    if (!parent.static_classes.empty()) {
        return parent.static_classes.back();
    }
    if (!s.static_classes.empty()) {
        return s.static_classes.back() + "_items";
    }
    return s.tag_name + "_items";
}

struct SlotDiagStat {
    uint32_t populated_records = 0;
    uint32_t total_values = 0;
    uint32_t conforming_values = 0;
    uint32_t last_seen_record = UINT32_MAX;
};

struct DiagCollector {
    const CompiledModel *model = nullptr;
    std::vector<SlotDiagStat> slot_stats;
    uint32_t current_record_idx = 0;
    uint64_t simhash_sum = 0;
    uint8_t max_simhash_hamming = 0;
    uint32_t simhash_count = 0;

    explicit DiagCollector(const CompiledModel &m)
        : model(&m), slot_stats(m.slots.size()) {}

    void begin_record(uint32_t rec_idx) noexcept {
        current_record_idx = rec_idx;
    }

    void record_value(int32_t slot_id, std::string_view val, std::string_view attr_name = "") noexcept {
        if (slot_id < 0 || static_cast<size_t>(slot_id) >= slot_stats.size()) {
            return;
        }
        auto &st = slot_stats[static_cast<size_t>(slot_id)];
        if (st.last_seen_record != current_record_idx) {
            st.last_seen_record = current_record_idx;
            st.populated_records += 1;
        }
        st.total_values += 1;
        if (value_matches_slot_type(val, model->slots[static_cast<size_t>(slot_id)].inferred_type, attr_name)) {
            st.conforming_values += 1;
        }
    }

    void record_simhash(uint64_t sig) noexcept {
        if (!model->baseline.has_baseline) {
            return;
        }
        const uint8_t d = hamming_distance(sig, model->baseline.centroid_simhash);
        simhash_sum += d;
        if (d > max_simhash_hamming) {
            max_simhash_hamming = d;
        }
        simhash_count += 1;
    }
};

struct EvalWorkspace {
    std::vector<uint32_t> child_buf;
    std::string text_scratch;
    std::string json_out;
    DiagCollector *diag = nullptr;
};

void emit_field_prefix(std::string &out, bool &has_field, std::string_view key) {
    if (has_field) out.push_back(',');
    has_field = true;
    append_json_escaped(out, key);
    out.push_back(':');
}

void extract_node_slots(
    const CompiledModel &model,
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    EvalWorkspace &ws,
    bool &has_field);

void extract_children(
    const CompiledModel &model,
    const SchemaNode &parent_schema,
    const FlatDom &dom,
    size_t child_base,
    size_t n,
    const StringInterner &interner,
    EvalWorkspace &ws,
    bool &has_field) {
    const size_t m = parent_schema.children.size();
    if (m == 0 || n == 0) {
        return;
    }

    size_t t_cursor = 0;
    for (size_t si = 0; si < m && t_cursor < n; ++si) {
        const SchemaNode &sc = parent_schema.children[si];

        if (sc.is_repeating) {
            size_t stop_t = n;
            for (size_t next_si = si + 1; next_si < m; ++next_si) {
                const SchemaNode &anchor = parent_schema.children[next_si];
                if (!anchor.is_optional && !anchor.is_repeating) {
                    for (size_t tk = t_cursor; tk < n; ++tk) {
                        if (node_matches_schema_anchor(anchor, dom, ws.child_buf[child_base + tk], interner)) {
                            stop_t = tk;
                            break;
                        }
                    }
                    break;
                }
            }

            if (is_single_text_repeating_node(sc)) {
                const std::string &key = model.slots[static_cast<size_t>(sc.text_slot_id)].name;
                const size_t rollback = ws.json_out.size();
                const bool prev_has = has_field;
                emit_field_prefix(ws.json_out, has_field, key);
                ws.json_out.push_back('[');
                size_t arr_count = 0;
                for (size_t tk = t_cursor; tk < stop_t; ++tk) {
                    const uint32_t t_node = ws.child_buf[child_base + tk];
                    if (node_matches_schema_anchor(sc, dom, t_node, interner)) {
                        append_subtree_text(dom, t_node, ws.text_scratch);
                        strip_text_affixes(ws.text_scratch, sc.text_prefix_strip, sc.text_suffix_strip);
                        if (!ws.text_scratch.empty()) {
                            if (arr_count > 0) ws.json_out.push_back(',');
                            append_json_escaped(ws.json_out, ws.text_scratch);
                            if (ws.diag != nullptr) {
                                ws.diag->record_value(sc.text_slot_id, ws.text_scratch);
                            }
                            ++arr_count;
                        }
                        t_cursor = tk + 1;
                    }
                }
                if (arr_count == 0) {
                    ws.json_out.resize(rollback);
                    has_field = prev_has;
                } else {
                    ws.json_out.push_back(']');
                }
            } else if (is_single_attr_repeating_node(sc)) {
                const std::string &attr_name = sc.dynamic_attrs[0].first;
                const std::string &key = model.slots[static_cast<size_t>(sc.dynamic_attrs[0].second)].name;
                const size_t rollback = ws.json_out.size();
                const bool prev_has = has_field;
                emit_field_prefix(ws.json_out, has_field, key);
                ws.json_out.push_back('[');
                size_t arr_count = 0;
                for (size_t tk = t_cursor; tk < stop_t; ++tk) {
                    const uint32_t t_node = ws.child_buf[child_base + tk];
                    if (node_matches_schema_anchor(sc, dom, t_node, interner)) {
                        if (has_attr(dom, t_node, interner, attr_name)) {
                            const std::string_view val = find_attr_value(dom, t_node, interner, attr_name);
                            if (arr_count > 0) ws.json_out.push_back(',');
                            append_json_escaped(ws.json_out, val);
                            if (ws.diag != nullptr) {
                                ws.diag->record_value(sc.dynamic_attrs[0].second, val, attr_name);
                            }
                            ++arr_count;
                        }
                        t_cursor = tk + 1;
                    }
                }
                if (arr_count == 0) {
                    ws.json_out.resize(rollback);
                    has_field = prev_has;
                } else {
                    ws.json_out.push_back(']');
                }
            } else {
                const std::string key = derive_repeating_array_key(model, sc, parent_schema);
                const size_t rollback = ws.json_out.size();
                const bool prev_has = has_field;
                emit_field_prefix(ws.json_out, has_field, key);
                ws.json_out.push_back('[');
                size_t arr_count = 0;
                for (size_t tk = t_cursor; tk < stop_t; ++tk) {
                    const uint32_t t_node = ws.child_buf[child_base + tk];
                    if (node_matches_schema_anchor(sc, dom, t_node, interner)) {
                        const size_t obj_start = ws.json_out.size();
                        if (arr_count > 0) ws.json_out.push_back(',');
                        ws.json_out.push_back('{');
                        bool sub_has = false;
                        extract_node_slots(model, sc, dom, t_node, interner, ws, sub_has);
                        if (!sub_has) {
                            ws.json_out.resize(obj_start);
                        } else {
                            ws.json_out.push_back('}');
                            ++arr_count;
                        }
                        t_cursor = tk + 1;
                    }
                }
                if (arr_count == 0) {
                    ws.json_out.resize(rollback);
                    has_field = prev_has;
                } else {
                    ws.json_out.push_back(']');
                }
            }
            continue;
        }

        size_t limit = n;
        if (sc.is_optional) {
            for (size_t next_si = si + 1; next_si < m; ++next_si) {
                const SchemaNode &anchor = parent_schema.children[next_si];
                if (!anchor.is_optional && !anchor.is_repeating) {
                    for (size_t tk = t_cursor; tk < n; ++tk) {
                        if (node_matches_schema_anchor(anchor, dom, ws.child_buf[child_base + tk], interner)) {
                            limit = tk;
                            break;
                        }
                    }
                    break;
                }
            }
        }

        for (size_t tk = t_cursor; tk < limit; ++tk) {
            const uint32_t t_node = ws.child_buf[child_base + tk];
            if (node_matches_schema_anchor(sc, dom, t_node, interner)) {
                extract_node_slots(model, sc, dom, t_node, interner, ws, has_field);
                t_cursor = tk + 1;
                break;
            }
        }
    }
}

void extract_node_slots(
    const CompiledModel &model,
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    EvalWorkspace &ws,
    bool &has_field) {
    // 1. Text slot
    if (schema.text_slot_id >= 0) {
        if (schema.children.empty()) {
            append_subtree_text(dom, node_idx, ws.text_scratch);
        } else {
            append_direct_text(dom, node_idx, ws.text_scratch);
        }
        strip_text_affixes(ws.text_scratch, schema.text_prefix_strip, schema.text_suffix_strip);
        if (!ws.text_scratch.empty()) {
            const std::string &name = model.slots[static_cast<size_t>(schema.text_slot_id)].name;
            emit_field_prefix(ws.json_out, has_field, name);
            append_json_escaped(ws.json_out, ws.text_scratch);
            if (ws.diag != nullptr) {
                ws.diag->record_value(schema.text_slot_id, ws.text_scratch);
            }
        }
    }

    // 2. Dynamic class slot
    if (schema.class_slot_id >= 0) {
        const FlatNode &fn = dom.nodes[node_idx];
        ws.text_scratch.clear();
        for (uint16_t i = 0; i < fn.class_span_len; ++i) {
            const std::string_view tok = interner.resolve(dom.class_token_ids[fn.class_span_offset + i]);
            if (tok.empty()) continue;
            if (model.ignore_hashed_classes && is_hashed_class(tok)) continue;
            const bool is_static = std::find(
                schema.static_classes.begin(), schema.static_classes.end(), tok) != schema.static_classes.end();
            if (is_static) continue;
            if (!ws.text_scratch.empty()) ws.text_scratch.push_back(' ');
            ws.text_scratch.append(tok);
        }
        if (!ws.text_scratch.empty()) {
            const std::string &name = model.slots[static_cast<size_t>(schema.class_slot_id)].name;
            emit_field_prefix(ws.json_out, has_field, name);
            append_json_escaped(ws.json_out, ws.text_scratch);
            if (ws.diag != nullptr) {
                ws.diag->record_value(schema.class_slot_id, ws.text_scratch);
            }
        }
    }

    // 3. Dynamic attributes
    for (const auto &[attr_name, slot_id] : schema.dynamic_attrs) {
        if (slot_id >= 0 && has_attr(dom, node_idx, interner, attr_name)) {
            const std::string_view val = find_attr_value(dom, node_idx, interner, attr_name);
            const std::string &name = model.slots[static_cast<size_t>(slot_id)].name;
            emit_field_prefix(ws.json_out, has_field, name);
            append_json_escaped(ws.json_out, val);
            if (ws.diag != nullptr) {
                ws.diag->record_value(slot_id, val, attr_name);
            }
        }
    }

    // 4. Child schema nodes
    if (!schema.children.empty()) {
        const size_t child_base = ws.child_buf.size();
        for (uint32_t c = dom.nodes[node_idx].first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                const uint32_t eff_c = model.enable_wrapper_contraction
                    ? unwrap_transparent(dom, c, interner)
                    : c;
                ws.child_buf.push_back(eff_c);
            }
        }
        const size_t n = ws.child_buf.size() - child_base;
        extract_children(model, schema, dom, child_base, n, interner, ws, has_field);
        ws.child_buf.resize(child_base);
    }
}

size_t extract_records_core(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner,
    const ContainerLocateResult &loc,
    EvalWorkspace &ws) {
    ws.json_out.append("{\"records\":[");
    size_t rec_count = 0;
    const uint32_t container_idx = loc.container_idx;
    if (container_idx != EIDOS_NO_NODE) {
        if (model.is_doc_root_fallback) {
            const size_t rec_start = ws.json_out.size();
            ws.json_out.push_back('{');
            if (ws.diag != nullptr) ws.diag->begin_record(static_cast<uint32_t>(rec_count));
            bool has_field = false;
            extract_node_slots(model, model.record_schema, dom, container_idx, interner, ws, has_field);
            if (!has_field) {
                ws.json_out.resize(rec_start);
            } else {
                ws.json_out.push_back('}');
                if (ws.diag != nullptr && container_idx < dom.nodes.size()) {
                    ws.diag->record_simhash(dom.nodes[container_idx].simhash);
                }
                ++rec_count;
            }
        } else {
            std::vector<uint32_t> children;
            children.reserve(64);
            for (uint32_t c = dom.nodes[container_idx].first_child_idx;
                 c != EIDOS_NO_NODE;
                 c = dom.nodes[c].next_sibling_idx) {
                if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                    children.push_back(c);
                }
            }

            if (model.stride == 1 && !model.record_schema.is_virtual_record) {
                for (uint32_t ch : children) {
                    if (node_matches_schema_anchor(model.record_schema, dom, ch, interner)) {
                        const size_t rec_start = ws.json_out.size();
                        if (rec_count > 0) ws.json_out.push_back(',');
                        ws.json_out.push_back('{');
                        if (ws.diag != nullptr) ws.diag->begin_record(static_cast<uint32_t>(rec_count));
                        bool has_field = false;
                        extract_node_slots(model, model.record_schema, dom, ch, interner, ws, has_field);
                        if (!has_field) {
                            ws.json_out.resize(rec_start);
                        } else {
                            ws.json_out.push_back('}');
                            if (ws.diag != nullptr && ch < dom.nodes.size()) {
                                ws.diag->record_simhash(dom.nodes[ch].simhash);
                            }
                            ++rec_count;
                        }
                    }
                }
            } else if (model.record_schema.is_virtual_record) {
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
                        const size_t rec_start = ws.json_out.size();
                        if (rec_count > 0) ws.json_out.push_back(',');
                        ws.json_out.push_back('{');
                        if (ws.diag != nullptr) ws.diag->begin_record(static_cast<uint32_t>(rec_count));
                        bool has_field = false;
                        for (size_t j = 0; j < k; ++j) {
                            extract_node_slots(
                                model, model.record_schema.children[j], dom,
                                children[pos + j], interner, ws, has_field);
                        }
                        if (!has_field) {
                            ws.json_out.resize(rec_start);
                        } else {
                            ws.json_out.push_back('}');
                            if (ws.diag != nullptr) {
                                uint64_t sig = 0;
                                for (size_t j = 0; j < k; ++j) {
                                    const uint32_t ridx = children[pos + j];
                                    if (ridx < dom.nodes.size()) {
                                        const uint64_t nsh = dom.nodes[ridx].simhash;
                                        sig ^= (j == 0) ? nsh : mix64(nsh ^ static_cast<uint64_t>(j));
                                    }
                                }
                                ws.diag->record_simhash(sig);
                            }
                            ++rec_count;
                        }
                        pos += k;
                    } else {
                        ++pos;
                    }
                }
            }
        }
    }
    ws.json_out.push_back(']');
    return rec_count;
}

void append_float(std::string &out, double val) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", val);
    out.append(buf);
}

void append_diagnostics_object(
    std::string &out,
    const CompiledModel &model,
    const ContainerLocateResult &loc,
    size_t rec_count,
    const DiagCollector &diag,
    const DiagConfig &cfg,
    const std::vector<std::string> &extra_gates) {
    const bool container_found = (loc.container_idx != EIDOS_NO_NODE);
    const uint8_t eff_max_hamming = (cfg.max_simhash_hamming > 0)
        ? cfg.max_simhash_hamming
        : model.simhash_max_hamming;
    const double avg_hamming = (diag.simhash_count > 0)
        ? static_cast<double>(diag.simhash_sum) / static_cast<double>(diag.simhash_count)
        : 0.0;

    std::vector<std::string> failed_gates = extra_gates;
    if (!container_found &&
        std::find(failed_gates.begin(), failed_gates.end(), "container_not_found") == failed_gates.end()) {
        failed_gates.emplace_back("container_not_found");
    }
    if (rec_count < cfg.min_record_count && container_found) {
        failed_gates.emplace_back("min_record_count");
    }

    for (size_t i = 0; i < model.slots.size(); ++i) {
        const auto &sm = model.slots[i];
        const auto &st = diag.slot_stats[i];
        const double fill_rate = (rec_count > 0)
            ? static_cast<double>(st.populated_records) / static_cast<double>(rec_count)
            : 0.0;
        const double type_conf = (st.total_values > 0)
            ? static_cast<double>(st.conforming_values) / static_cast<double>(st.total_values)
            : 1.0;

        if (sm.required && rec_count > 0 && fill_rate + 1e-6 < static_cast<double>(cfg.min_required_fill_rate)) {
            failed_gates.push_back("required_slot_fill_rate:" + sm.name);
        }
        if (sm.inferred_type != SlotType::TEXT &&
            sm.inferred_type != SlotType::CLASS_LIST &&
            st.total_values > 0 &&
            type_conf + 1e-6 < static_cast<double>(cfg.min_type_conformance)) {
            failed_gates.push_back("slot_type_drift:" + sm.name);
        }
    }

    if (model.baseline.has_baseline && diag.simhash_count > 0 &&
        avg_hamming > static_cast<double>(eff_max_hamming)) {
        failed_gates.emplace_back("structural_simhash_drift");
    }

    if (cfg.max_cardinality_drop_ratio > 0.0f &&
        model.baseline.has_baseline &&
        model.baseline.train_record_count_min > 0 &&
        container_found) {
        const double min_expected = static_cast<double>(model.baseline.train_record_count_min) *
            (1.0 - static_cast<double>(cfg.max_cardinality_drop_ratio));
        if (static_cast<double>(rec_count) + 1e-6 < min_expected) {
            failed_gates.emplace_back("cardinality_drop");
        }
    }

    const bool healthy = failed_gates.empty();
    out.append(",\"diagnostics\":{\"healthy\":");
    out.append(healthy ? "true" : "false");

    out.append(",\"failed_gates\":[");
    for (size_t i = 0; i < failed_gates.size(); ++i) {
        if (i > 0) out.push_back(',');
        append_json_escaped(out, failed_gates[i]);
    }
    out.append("],\"container\":{\"found\":");
    out.append(container_found ? "true" : "false");
    out.append(",\"matched_via_anchor\":");
    out.append(loc.matched_via_anchor ? "true" : "false");
    out.append(",\"broken_anchor_step\":");
    out.append(std::to_string(loc.broken_anchor_step));
    out.append(",\"anchor_step_count\":");
    out.append(std::to_string(loc.anchor_step_count));

    out.append("},\"structural_drift\":{\"has_baseline\":");
    out.append(model.baseline.has_baseline ? "true" : "false");
    out.append(",\"avg_simhash_hamming\":");
    append_float(out, avg_hamming);
    out.append(",\"max_simhash_hamming\":");
    out.append(std::to_string(diag.max_simhash_hamming));
    out.append(",\"threshold\":");
    out.append(std::to_string(eff_max_hamming));

    const int64_t baseline_min = model.baseline.has_baseline
        ? static_cast<int64_t>(model.baseline.train_record_count_min)
        : 0;
    const int64_t baseline_max = model.baseline.has_baseline
        ? static_cast<int64_t>(model.baseline.train_record_count_max)
        : 0;
    const int64_t delta = model.baseline.has_baseline
        ? (static_cast<int64_t>(rec_count) - baseline_min)
        : 0;

    out.append("},\"cardinality\":{\"extracted_records\":");
    out.append(std::to_string(rec_count));
    out.append(",\"baseline_min\":");
    out.append(std::to_string(baseline_min));
    out.append(",\"baseline_max\":");
    out.append(std::to_string(baseline_max));
    out.append(",\"delta\":");
    out.append(std::to_string(delta));

    out.append("},\"slots\":[");
    for (size_t i = 0; i < model.slots.size(); ++i) {
        if (i > 0) out.push_back(',');
        const auto &sm = model.slots[i];
        const auto &st = diag.slot_stats[i];
        const double fill_rate = (rec_count > 0)
            ? static_cast<double>(st.populated_records) / static_cast<double>(rec_count)
            : 0.0;
        const double type_conf = (st.total_values > 0)
            ? static_cast<double>(st.conforming_values) / static_cast<double>(st.total_values)
            : 1.0;

        out.append("{\"name\":");
        append_json_escaped(out, sm.name);
        out.append(",\"required\":");
        out.append(sm.required ? "true" : "false");
        out.append(",\"expected_type\":");
        append_json_escaped(out, slot_type_name(sm.inferred_type));
        out.append(",\"populated_records\":");
        out.append(std::to_string(st.populated_records));
        out.append(",\"fill_rate\":");
        append_float(out, fill_rate);
        out.append(",\"type_conformance\":");
        append_float(out, type_conf);
        out.push_back('}');
    }
    out.append("]}}");
}

} // namespace

ContainerSpec build_container_spec(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &cand,
    bool ignore_hashed_classes) {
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

    // Compute invariant non-hashed classes across all matched container nodes
    std::vector<std::string> candidate_classes;
    {
        const FlatNode &fn = rdom.nodes[ref_c];
        for (uint16_t i = 0; i < fn.class_span_len; ++i) {
            const std::string_view tok = interner.resolve(rdom.class_token_ids[fn.class_span_offset + i]);
            if (!ignore_hashed_classes || !is_hashed_class(tok)) {
                candidate_classes.emplace_back(tok);
            }
        }
    }
    for (size_t d = 0; d < cand.container_node_per_doc.size(); ++d) {
        const uint32_t c_idx = cand.container_node_per_doc[d];
        if (c_idx == EIDOS_NO_NODE) continue;
        std::erase_if(candidate_classes, [&](const std::string &cls) {
            const FlatNode &fn = doms[d].nodes[c_idx];
            for (uint16_t i = 0; i < fn.class_span_len; ++i) {
                if (interner.resolve(doms[d].class_token_ids[fn.class_span_offset + i]) == cls) {
                    return false;
                }
            }
            return true;
        });
    }
    spec.static_classes = std::move(candidate_classes);

    // Static attributes common across all matched container nodes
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
                if (!has_attr(doms[d], c_idx, interner, key) ||
                    find_attr_value(doms[d], c_idx, interner, key) != val) {
                    all_same = false;
                    break;
                }
            }
            if (all_same) {
                spec.static_attrs.emplace_back(key, val);
            }
        }
    }

    // Build top-down relative anchor path from <body> (or root) to ref_c
    const uint32_t body_idx = find_body_or_root(rdom, interner);
    std::vector<AnchorStep> reversed_path;
    for (uint32_t cur = ref_c; cur != EIDOS_NO_NODE; cur = rdom.nodes[cur].parent_idx) {
        AnchorStep step;
        step.tag_name = std::string(interner.resolve(rdom.nodes[cur].tag_id));
        step.sibling_index_fallback = compute_element_sibling_index(rdom, cur);
        if (cur == ref_c) {
            step.required_classes = spec.static_classes;
        } else {
            const FlatNode &fn = rdom.nodes[cur];
            for (uint16_t i = 0; i < fn.class_span_len; ++i) {
                const std::string_view tok = interner.resolve(rdom.class_token_ids[fn.class_span_offset + i]);
                if (!ignore_hashed_classes || !is_hashed_class(tok)) {
                    step.required_classes.emplace_back(tok);
                }
            }
        }
        const std::string_view id_val = find_attr_value(rdom, cur, interner, "id");
        if (!id_val.empty()) {
            step.required_id = std::string(id_val);
        }
        reversed_path.push_back(std::move(step));
        if (cur == body_idx) {
            break;
        }
    }
    std::reverse(reversed_path.begin(), reversed_path.end());
    spec.anchor_path = std::move(reversed_path);

    // Build bottom-up LandmarkAnchor from nearest preceding heading or id/testid/aria-label sibling
    auto try_extract_landmark = [&](uint32_t cand_node, uint32_t up_steps,
                                    std::vector<std::string> down_tags) -> bool {
        if (cand_node == EIDOS_NO_NODE || rdom.nodes[cand_node].kind != FlatNodeKind::ELEMENT) {
            return false;
        }
        const std::string_view tag = interner.resolve(rdom.nodes[cand_node].tag_id);
        const std::string_view id_v = find_attr_value(rdom, cand_node, interner, "id");
        const std::string_view tid_v = find_attr_value(rdom, cand_node, interner, "data-testid");
        const std::string_view aria_v = find_attr_value(rdom, cand_node, interner, "aria-label");
        const bool is_heading = (tag == "h1" || tag == "h2" || tag == "h3" ||
                                 tag == "h4" || tag == "h5" || tag == "h6");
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

std::string extract_to_json(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner) {
    EvalWorkspace ws;
    ws.child_buf.reserve(64);
    ws.text_scratch.reserve(256);
    ws.json_out.reserve(dom.text_arena.size() + 256);

    const ContainerLocateResult loc = locate_container_detailed(model, dom, interner);
    (void)extract_records_core(model, dom, interner, loc, ws);
    ws.json_out.push_back('}');
    return std::move(ws.json_out);
}

std::string extract_with_diagnostics_json(
    const CompiledModel &model,
    FlatDom &dom,
    const StringInterner &interner,
    const DiagConfig &cfg) {
    if (model.baseline.has_baseline) {
        compute_simhashes(dom, interner, model.ignore_hashed_classes);
    }

    DiagCollector diag(model);
    EvalWorkspace ws;
    ws.child_buf.reserve(64);
    ws.text_scratch.reserve(256);
    ws.json_out.reserve(dom.text_arena.size() + 1024);
    ws.diag = &diag;

    const ContainerLocateResult loc = locate_container_detailed(model, dom, interner);
    const size_t rec_count = extract_records_core(model, dom, interner, loc, ws);
    append_diagnostics_object(ws.json_out, model, loc, rec_count, diag, cfg, {});
    return std::move(ws.json_out);
}

std::string build_unhealthy_diag_json(
    const CompiledModel &model,
    std::string_view failed_gate) {
    DiagCollector diag(model);
    ContainerLocateResult loc;
    loc.anchor_step_count = static_cast<uint32_t>(model.container.anchor_path.size());
    std::string out = "{\"records\":[]";
    std::vector<std::string> gates;
    if (!failed_gate.empty()) {
        gates.emplace_back(failed_gate);
    }
    append_diagnostics_object(out, model, loc, 0, diag, DiagConfig{}, gates);
    return out;
}

} // namespace eidos
