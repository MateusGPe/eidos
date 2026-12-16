#include "eval/record_extractor.hpp"
#include "eval/value_normalizer.hpp"

#include "classifier.hpp"
#include "common/dom_text.hpp"
#include "common/json_escape.hpp"
#include "evaluator.hpp"
#include "fingerprint.hpp"

#include <algorithm>

namespace eidos::eval {
namespace {

using common::append_direct_text;
using common::append_json_escaped;
using common::append_subtree_text;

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

std::string derive_repeating_array_key(
    const CompiledModel &model,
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

void emit_field_prefix(std::string &out, bool &has_field, std::string_view key) {
    if (has_field) out.push_back(',');
    has_field = true;
    append_json_escaped(out, key);
    out.push_back(':');
}

inline void emit_json_slot_scalar(
    const CompiledModel &model,
    int32_t slot_id,
    std::string_view val,
    EvalWorkspace &ws) {
    if (ws.normalize_values &&
        slot_id >= 0 &&
        static_cast<size_t>(slot_id) < model.slots.size()) {
        append_normalized_json_value(
            ws.json_out,
            val,
            model.slots[static_cast<size_t>(slot_id)].inferred_type,
            ws.base_url,
            RuntimeContext::global().snapshot().get());
    } else {
        append_json_escaped(ws.json_out, val);
    }
}

inline void emit_slot_value(
    const CompiledModel &model,
    int32_t slot_id,
    std::string_view val,
    EvalWorkspace &ws,
    bool &has_field,
    std::string_view attr_name = "") {
    const std::string &name = model.slots[static_cast<size_t>(slot_id)].name;
    emit_field_prefix(ws.json_out, has_field, name);
    emit_json_slot_scalar(model, slot_id, val, ws);
    if (ws.diag != nullptr) {
        ws.diag->record_value(slot_id, val, attr_name);
    }
}

void resolve_schema_node_at(
    const SchemaNode &schema,
    const StringInterner &interner,
    EvalWorkspace &ws,
    uint32_t self_idx) {
    ResolvedSchemaNode r;
    r.tag_id = interner.find(schema.tag_name);
    r.class_id_offset = static_cast<uint32_t>(ws.resolved_class_ids.size());
    r.class_id_len = static_cast<uint16_t>(schema.static_classes.size());
    for (const std::string &cls : schema.static_classes) {
        const uint32_t cid = interner.find(cls);
        if (cid == 0) {
            r.all_classes_present = false;
        }
        ws.resolved_class_ids.push_back(cid);
    }
    r.attr_id_offset = static_cast<uint32_t>(ws.resolved_attr_ids.size());
    r.attr_id_len = static_cast<uint16_t>(schema.dynamic_attrs.size());
    for (const auto &[attr_name, slot_id] : schema.dynamic_attrs) {
        (void)slot_id;
        ws.resolved_attr_ids.push_back(interner.find(attr_name));
    }
    const uint32_t child_base = static_cast<uint32_t>(ws.resolved_nodes.size());
    r.child_resolved_base = child_base;
    ws.resolved_nodes[self_idx] = r;

    if (!schema.children.empty()) {
        ws.resolved_nodes.resize(child_base + schema.children.size());
        for (size_t i = 0; i < schema.children.size(); ++i) {
            resolve_schema_node_at(
                schema.children[i], interner, ws, child_base + static_cast<uint32_t>(i));
        }
    }
}

void resolve_schema_tree(
    const SchemaNode &root,
    const StringInterner &interner,
    EvalWorkspace &ws) {
    ws.resolved_nodes.clear();
    ws.resolved_class_ids.clear();
    ws.resolved_attr_ids.clear();
    ws.resolved_nodes.resize(1);
    resolve_schema_node_at(root, interner, ws, 0);
}

[[nodiscard]] inline bool node_matches_resolved_anchor(
    const EvalWorkspace &ws,
    uint32_t resolved_idx,
    const FlatDom &dom,
    uint32_t node_idx) noexcept {
    const FlatNode &fn = dom.nodes[node_idx];
    if (fn.kind != FlatNodeKind::ELEMENT) {
        return false;
    }
    const ResolvedSchemaNode &rs = ws.resolved_nodes[resolved_idx];
    if (rs.tag_id == 0 || fn.tag_id != rs.tag_id) {
        return false;
    }
    if (rs.class_id_len == 0) {
        return true;
    }
    if (!rs.all_classes_present || fn.class_span_len < rs.class_id_len) {
        return false;
    }
    for (uint16_t ri = 0; ri < rs.class_id_len; ++ri) {
        const uint32_t req_id = ws.resolved_class_ids[rs.class_id_offset + ri];
        bool found = false;
        for (uint16_t ci = 0; ci < fn.class_span_len; ++ci) {
            if (dom.class_token_ids[fn.class_span_offset + ci] == req_id) {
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

[[nodiscard]] inline bool try_find_attr_value_by_id(
    const FlatDom &dom,
    uint32_t node_idx,
    uint32_t attr_name_id,
    std::string_view &out_val) noexcept {
    if (attr_name_id == 0) {
        return false;
    }
    const FlatNode &fn = dom.nodes[node_idx];
    for (uint16_t i = 0; i < fn.attr_span_len; ++i) {
        const FlatAttr &fa = dom.attrs[fn.attr_span_offset + i];
        if (fa.name_id == attr_name_id) {
            out_val = dom.attr_value_view(fa);
            return true;
        }
    }
    return false;
}

void extract_node_slots(
    const CompiledModel &model,
    const SchemaNode &schema,
    uint32_t resolved_idx,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    EvalWorkspace &ws,
    bool &has_field);

void extract_children(
    const CompiledModel &model,
    const SchemaNode &parent_schema,
    uint32_t parent_resolved_idx,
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
    const uint32_t child_res_base = ws.resolved_nodes[parent_resolved_idx].child_resolved_base;

    size_t t_cursor = 0;
    for (size_t si = 0; si < m && t_cursor < n; ++si) {
        const SchemaNode &sc = parent_schema.children[si];
        const uint32_t sc_res_idx = child_res_base + static_cast<uint32_t>(si);

        if (sc.is_repeating) {
            size_t stop_t = n;
            for (size_t next_si = si + 1; next_si < m; ++next_si) {
                const SchemaNode &anchor = parent_schema.children[next_si];
                if (!anchor.is_optional && !anchor.is_repeating) {
                    const uint32_t anchor_res_idx = child_res_base + static_cast<uint32_t>(next_si);
                    for (size_t tk = t_cursor; tk < n; ++tk) {
                        if (node_matches_resolved_anchor(ws, anchor_res_idx, dom, ws.child_buf[child_base + tk])) {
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
                    if (node_matches_resolved_anchor(ws, sc_res_idx, dom, t_node)) {
                        append_subtree_text(dom, t_node, ws.text_scratch);
                        strip_text_affixes(ws.text_scratch, sc.text_prefix_strip, sc.text_suffix_strip);
                        if (!ws.text_scratch.empty()) {
                            if (arr_count > 0) ws.json_out.push_back(',');
                            emit_json_slot_scalar(model, sc.text_slot_id, ws.text_scratch, ws);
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
                const uint32_t attr_name_id = ws.resolved_attr_ids[ws.resolved_nodes[sc_res_idx].attr_id_offset];
                const std::string &key = model.slots[static_cast<size_t>(sc.dynamic_attrs[0].second)].name;
                const size_t rollback = ws.json_out.size();
                const bool prev_has = has_field;
                emit_field_prefix(ws.json_out, has_field, key);
                ws.json_out.push_back('[');
                size_t arr_count = 0;
                for (size_t tk = t_cursor; tk < stop_t; ++tk) {
                    const uint32_t t_node = ws.child_buf[child_base + tk];
                    if (node_matches_resolved_anchor(ws, sc_res_idx, dom, t_node)) {
                        std::string_view val;
                        if (try_find_attr_value_by_id(dom, t_node, attr_name_id, val)) {
                            if (arr_count > 0) ws.json_out.push_back(',');
                            emit_json_slot_scalar(model, sc.dynamic_attrs[0].second, val, ws);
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
                    if (node_matches_resolved_anchor(ws, sc_res_idx, dom, t_node)) {
                        const size_t obj_start = ws.json_out.size();
                        if (arr_count > 0) ws.json_out.push_back(',');
                        ws.json_out.push_back('{');
                        bool sub_has = false;
                        extract_node_slots(model, sc, sc_res_idx, dom, t_node, interner, ws, sub_has);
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
                    const uint32_t anchor_res_idx = child_res_base + static_cast<uint32_t>(next_si);
                    for (size_t tk = t_cursor; tk < n; ++tk) {
                        if (node_matches_resolved_anchor(ws, anchor_res_idx, dom, ws.child_buf[child_base + tk])) {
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
            if (node_matches_resolved_anchor(ws, sc_res_idx, dom, t_node)) {
                extract_node_slots(model, sc, sc_res_idx, dom, t_node, interner, ws, has_field);
                t_cursor = tk + 1;
                break;
            }
        }
    }
}

void extract_node_slots(
    const CompiledModel &model,
    const SchemaNode &schema,
    uint32_t resolved_idx,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    EvalWorkspace &ws,
    bool &has_field) {
    if (schema.text_slot_id >= 0) {
        if (schema.children.empty()) {
            append_subtree_text(dom, node_idx, ws.text_scratch);
        } else {
            append_direct_text(dom, node_idx, ws.text_scratch);
        }
        strip_text_affixes(ws.text_scratch, schema.text_prefix_strip, schema.text_suffix_strip);
        if (!ws.text_scratch.empty()) {
            emit_slot_value(model, schema.text_slot_id, ws.text_scratch, ws, has_field);
        }
    }

    if (schema.class_slot_id >= 0) {
        const FlatNode &fn = dom.nodes[node_idx];
        const ResolvedSchemaNode &rs = ws.resolved_nodes[resolved_idx];
        ws.text_scratch.clear();
        for (uint16_t i = 0; i < fn.class_span_len; ++i) {
            const uint32_t cid = dom.class_token_ids[fn.class_span_offset + i];
            const std::string_view tok = interner.resolve(cid);
            if (tok.empty()) continue;
            if (model.ignore_hashed_classes && is_hashed_class(tok)) continue;
            bool is_static = false;
            for (uint16_t ri = 0; ri < rs.class_id_len; ++ri) {
                if (ws.resolved_class_ids[rs.class_id_offset + ri] == cid) {
                    is_static = true;
                    break;
                }
            }
            if (is_static) continue;
            if (!ws.text_scratch.empty()) ws.text_scratch.push_back(' ');
            ws.text_scratch.append(tok);
        }
        if (!ws.text_scratch.empty()) {
            emit_slot_value(model, schema.class_slot_id, ws.text_scratch, ws, has_field);
        }
    }

    const uint32_t attr_id_off = ws.resolved_nodes[resolved_idx].attr_id_offset;
    for (size_t ai = 0; ai < schema.dynamic_attrs.size(); ++ai) {
        const auto &[attr_name, slot_id] = schema.dynamic_attrs[ai];
        if (slot_id >= 0) {
            const uint32_t attr_name_id = ws.resolved_attr_ids[attr_id_off + ai];
            std::string_view val;
            if (try_find_attr_value_by_id(dom, node_idx, attr_name_id, val)) {
                emit_slot_value(model, slot_id, val, ws, has_field, attr_name);
            }
        }
    }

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
        extract_children(model, schema, resolved_idx, dom, child_base, n, interner, ws, has_field);
        ws.child_buf.resize(child_base);
    }
}

} // namespace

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
        resolve_schema_tree(model.record_schema, interner, ws);
        if (model.is_doc_root_fallback) {
            const size_t rec_start = ws.json_out.size();
            ws.json_out.push_back('{');
            if (ws.diag != nullptr) ws.diag->begin_record(static_cast<uint32_t>(rec_count));
            bool has_field = false;
            extract_node_slots(model, model.record_schema, 0, dom, container_idx, interner, ws, has_field);
            if (!has_field) {
                ws.json_out.resize(rec_start);
            } else {
                ws.json_out.push_back('}');
                if (ws.diag != nullptr && container_idx < dom.nodes.size()) {
                    ws.diag->record_simhash(dom.nodes[container_idx].simhash);
                }
                ++rec_count;
            }
        } else if (model.stride == 1 && !model.record_schema.is_virtual_record) {
            for (uint32_t ch = dom.nodes[container_idx].first_child_idx;
                 ch != EIDOS_NO_NODE;
                 ch = dom.nodes[ch].next_sibling_idx) {
                if (dom.nodes[ch].kind == FlatNodeKind::ELEMENT &&
                    node_matches_resolved_anchor(ws, 0, dom, ch)) {
                    const size_t rec_start = ws.json_out.size();
                    if (rec_count > 0) ws.json_out.push_back(',');
                    ws.json_out.push_back('{');
                    if (ws.diag != nullptr) ws.diag->begin_record(static_cast<uint32_t>(rec_count));
                    bool has_field = false;
                    extract_node_slots(model, model.record_schema, 0, dom, ch, interner, ws, has_field);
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
            const size_t child_base = ws.child_buf.size();
            for (uint32_t c = dom.nodes[container_idx].first_child_idx;
                 c != EIDOS_NO_NODE;
                 c = dom.nodes[c].next_sibling_idx) {
                if (dom.nodes[c].kind == FlatNodeKind::ELEMENT) {
                    ws.child_buf.push_back(c);
                }
            }
            const size_t n_children = ws.child_buf.size() - child_base;
            const size_t k = model.record_schema.children.size();
            const uint32_t child_res_base = ws.resolved_nodes[0].child_resolved_base;
            size_t pos = 0;
            while (pos + k <= n_children) {
                bool all_ok = true;
                for (size_t j = 0; j < k; ++j) {
                    if (!node_matches_resolved_anchor(
                            ws, child_res_base + static_cast<uint32_t>(j),
                            dom, ws.child_buf[child_base + pos + j])) {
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
                            model, model.record_schema.children[j],
                            child_res_base + static_cast<uint32_t>(j),
                            dom, ws.child_buf[child_base + pos + j], interner, ws, has_field);
                    }
                    if (!has_field) {
                        ws.json_out.resize(rec_start);
                    } else {
                        ws.json_out.push_back('}');
                        if (ws.diag != nullptr) {
                            uint64_t sig = 0;
                            for (size_t j = 0; j < k; ++j) {
                                const uint32_t ridx = ws.child_buf[child_base + pos + j];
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
            ws.child_buf.resize(child_base);
        }
    }
    ws.json_out.push_back(']');
    return rec_count;
}

PrimaryLocateResult locate_primary_or_cluster(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner) {
    ContainerLocateResult loc = locate_container_detailed(model, dom, interner);
    if (loc.container_idx == EIDOS_NO_NODE && !model.regions.empty()) {
        for (const auto &reg : model.regions) {
            if (!reg.region_name.starts_with("cluster_")) {
                continue;
            }
            const ContainerLocateResult cloc = locate_container_detailed(reg, dom, interner);
            if (cloc.container_idx != EIDOS_NO_NODE) {
                return {&reg, cloc};
            }
        }
    }
    return {&model, loc};
}

void append_regions_json(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner,
    EvalWorkspace &ws) {
    if (model.regions.empty()) {
        return;
    }
    ws.json_out.append(",\"regions\":[");
    for (size_t i = 0; i < model.regions.size(); ++i) {
        if (i > 0) {
            ws.json_out.push_back(',');
        }
        const auto &reg = model.regions[i];
        const ContainerLocateResult rloc = locate_container_detailed(reg, dom, interner);
        const size_t reg_start = ws.json_out.size();
        (void)extract_records_core(reg, dom, interner, rloc, ws);
        // extract_records_core appends "{\"records\":[...]"
        // Insert "\"name\":\"...\"," right after '{'
        ws.text_scratch.clear();
        ws.text_scratch.append("\"name\":");
        common::append_json_escaped(ws.text_scratch, reg.region_name);
        ws.text_scratch.push_back(',');
        ws.json_out.insert(reg_start + 1, ws.text_scratch);
        ws.json_out.push_back('}');
    }
    ws.json_out.push_back(']');
}

} // namespace eidos::eval

namespace eidos {

std::string_view extract_to_json_into(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner,
    eval::EvalWorkspace &ws) {
    ws.child_buf.clear();
    ws.text_scratch.clear();
    ws.json_out.clear();
    ws.diag = nullptr;
    if (ws.child_buf.capacity() < 64) ws.child_buf.reserve(64);
    if (ws.text_scratch.capacity() < 256) ws.text_scratch.reserve(256);
    const size_t desired_json = dom.text_arena.size() + 256;
    if (ws.json_out.capacity() < desired_json) ws.json_out.reserve(desired_json);

    const eval::PrimaryLocateResult primary = eval::locate_primary_or_cluster(model, dom, interner);
    (void)eval::extract_records_core(*primary.active_model, dom, interner, primary.loc, ws);
    eval::append_regions_json(model, dom, interner, ws);
    ws.json_out.push_back('}');
    return ws.json_out;
}

std::string extract_to_json(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner) {
    eval::EvalWorkspace ws;
    (void)extract_to_json_into(model, dom, interner, ws);
    return std::move(ws.json_out);
}

} // namespace eidos
