#include "evaluator.hpp"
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

uint32_t locate_container(const CompiledModel &model,
                          const FlatDom &dom,
                          const StringInterner &interner) {
    if (dom.nodes.empty()) {
        return EIDOS_NO_NODE;
    }
    if (model.is_doc_root_fallback) {
        return find_body_or_root(dom, interner);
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
            return cur;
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
    return best_container;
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

struct EvalWorkspace {
    std::vector<uint32_t> child_buf;
    std::string text_scratch;
    std::string json_out;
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
                        if (!ws.text_scratch.empty()) {
                            if (arr_count > 0) ws.json_out.push_back(',');
                            append_json_escaped(ws.json_out, ws.text_scratch);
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
                            if (arr_count > 0) ws.json_out.push_back(',');
                            append_json_escaped(ws.json_out, find_attr_value(dom, t_node, interner, attr_name));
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
        if (!ws.text_scratch.empty()) {
            const std::string &name = model.slots[static_cast<size_t>(schema.text_slot_id)].name;
            emit_field_prefix(ws.json_out, has_field, name);
            append_json_escaped(ws.json_out, ws.text_scratch);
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
        }
    }

    // 3. Dynamic attributes
    for (const auto &[attr_name, slot_id] : schema.dynamic_attrs) {
        if (slot_id >= 0 && has_attr(dom, node_idx, interner, attr_name)) {
            const std::string_view val = find_attr_value(dom, node_idx, interner, attr_name);
            const std::string &name = model.slots[static_cast<size_t>(slot_id)].name;
            emit_field_prefix(ws.json_out, has_field, name);
            append_json_escaped(ws.json_out, val);
        }
    }

    // 4. Child schema nodes
    if (!schema.children.empty()) {
        const size_t child_base = ws.child_buf.size();
        for (uint32_t c = dom.nodes[node_idx].first_child_idx;
             c != EIDOS_NO_NODE;
             c = dom.nodes[c].next_sibling_idx) {
            if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                ws.child_buf.push_back(c);
            }
        }
        const size_t n = ws.child_buf.size() - child_base;
        extract_children(model, schema, dom, child_base, n, interner, ws, has_field);
        ws.child_buf.resize(child_base);
    }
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
    ws.json_out.append("{\"records\":[");

    size_t rec_count = 0;
    const uint32_t container_idx = locate_container(model, dom, interner);
    if (container_idx != EIDOS_NO_NODE) {
        if (model.is_doc_root_fallback) {
            const size_t rec_start = ws.json_out.size();
            ws.json_out.push_back('{');
            bool has_field = false;
            extract_node_slots(model, model.record_schema, dom, container_idx, interner, ws, has_field);
            if (!has_field) {
                ws.json_out.resize(rec_start);
            } else {
                ws.json_out.push_back('}');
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
                        bool has_field = false;
                        extract_node_slots(model, model.record_schema, dom, ch, interner, ws, has_field);
                        if (!has_field) {
                            ws.json_out.resize(rec_start);
                        } else {
                            ws.json_out.push_back('}');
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

    ws.json_out.append("]}");
    return std::move(ws.json_out);
}

} // namespace eidos
