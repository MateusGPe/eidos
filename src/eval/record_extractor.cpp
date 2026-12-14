#include "eval/record_extractor.hpp"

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
        std::string name_prefix = "\"name\":";
        common::append_json_escaped(name_prefix, reg.region_name);
        name_prefix.push_back(',');
        ws.json_out.insert(reg_start + 1, name_prefix);
        ws.json_out.push_back('}');
    }
    ws.json_out.push_back(']');
}

} // namespace eidos::eval

namespace eidos {

std::string extract_to_json(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner) {
    eval::EvalWorkspace ws;
    ws.child_buf.reserve(64);
    ws.text_scratch.reserve(256);
    ws.json_out.reserve(dom.text_arena.size() + 256);

    const eval::PrimaryLocateResult primary = eval::locate_primary_or_cluster(model, dom, interner);
    (void)eval::extract_records_core(*primary.active_model, dom, interner, primary.loc, ws);
    eval::append_regions_json(model, dom, interner, ws);
    ws.json_out.push_back('}');
    return std::move(ws.json_out);
}

} // namespace eidos
