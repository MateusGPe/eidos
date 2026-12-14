#include "rule_compiler.hpp"
#include "fingerprint.hpp"

#include <jsoncons/json.hpp>

#include <cstdio>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace eidos {
namespace {

jsoncons::json serialize_schema_node(const SchemaNode &n) {
    jsoncons::json obj(jsoncons::json_object_arg);
    obj["tag_name"] = n.tag_name;
    obj["static_classes"] = n.static_classes;
    obj["has_dynamic_classes"] = n.has_dynamic_classes;
    obj["is_optional"] = n.is_optional;
    obj["is_repeating"] = n.is_repeating;
    obj["is_virtual_record"] = n.is_virtual_record;
    obj["text_slot_id"] = n.text_slot_id;
    obj["class_slot_id"] = n.class_slot_id;
    obj["static_text"] = n.static_text;
    if (!n.text_prefix_strip.empty()) {
        obj["text_prefix_strip"] = n.text_prefix_strip;
    }
    if (!n.text_suffix_strip.empty()) {
        obj["text_suffix_strip"] = n.text_suffix_strip;
    }

    jsoncons::json s_attrs(jsoncons::json_array_arg);
    for (const auto &[k, v] : n.static_attrs) {
        jsoncons::json p(jsoncons::json_object_arg);
        p["name"] = k;
        p["value"] = v;
        s_attrs.push_back(std::move(p));
    }
    obj["static_attrs"] = std::move(s_attrs);

    jsoncons::json d_attrs(jsoncons::json_array_arg);
    for (const auto &[k, sid] : n.dynamic_attrs) {
        jsoncons::json p(jsoncons::json_object_arg);
        p["name"] = k;
        p["slot_id"] = sid;
        d_attrs.push_back(std::move(p));
    }
    obj["dynamic_attrs"] = std::move(d_attrs);

    jsoncons::json ch(jsoncons::json_array_arg);
    for (const auto &c : n.children) {
        ch.push_back(serialize_schema_node(c));
    }
    obj["children"] = std::move(ch);
    return obj;
}

bool deserialize_schema_node(const jsoncons::json &obj,
                             size_t slot_count,
                             SchemaNode &out) {
    if (!obj.is_object() || !obj.contains("tag_name") || !obj["tag_name"].is_string()) {
        return false;
    }
    out.tag_name = obj["tag_name"].as<std::string>();
    if (out.tag_name.empty()) {
        return false;
    }

    auto valid_slot_id = [slot_count](int32_t sid) noexcept {
        return sid == -1 || (sid >= 0 && static_cast<size_t>(sid) < slot_count);
    };

    if (obj.contains("static_classes")) {
        if (!obj["static_classes"].is_array()) return false;
        for (const auto &el : obj["static_classes"].array_range()) {
            if (!el.is_string()) return false;
            out.static_classes.push_back(el.as<std::string>());
        }
    }

    out.has_dynamic_classes = obj.get_value_or<bool>("has_dynamic_classes", false);
    out.is_optional = obj.get_value_or<bool>("is_optional", false);
    out.is_repeating = obj.get_value_or<bool>("is_repeating", false);
    out.is_virtual_record = obj.get_value_or<bool>("is_virtual_record", false);
    out.text_slot_id = obj.get_value_or<int32_t>("text_slot_id", -1);
    out.class_slot_id = obj.get_value_or<int32_t>("class_slot_id", -1);
    out.static_text = obj.get_value_or<std::string>("static_text", "");
    out.text_prefix_strip = obj.get_value_or<std::string>("text_prefix_strip", "");
    out.text_suffix_strip = obj.get_value_or<std::string>("text_suffix_strip", "");

    if (!valid_slot_id(out.text_slot_id) || !valid_slot_id(out.class_slot_id)) {
        return false;
    }

    if (obj.contains("static_attrs")) {
        if (!obj["static_attrs"].is_array()) return false;
        for (const auto &el : obj["static_attrs"].array_range()) {
            if (!el.is_object() || !el.contains("name") || !el.contains("value")) return false;
            out.static_attrs.emplace_back(
                el["name"].as<std::string>(),
                el["value"].as<std::string>());
        }
    }

    if (obj.contains("dynamic_attrs")) {
        if (!obj["dynamic_attrs"].is_array()) return false;
        for (const auto &el : obj["dynamic_attrs"].array_range()) {
            if (!el.is_object() || !el.contains("name") || !el.contains("slot_id")) return false;
            const int32_t sid = el["slot_id"].as<int32_t>();
            if (sid < 0 || !valid_slot_id(sid)) return false;
            out.dynamic_attrs.emplace_back(el["name"].as<std::string>(), sid);
        }
    }

    if (obj.contains("children")) {
        if (!obj["children"].is_array()) return false;
        for (const auto &el : obj["children"].array_range()) {
            SchemaNode child;
            if (!deserialize_schema_node(el, slot_count, child)) {
                return false;
            }
            out.children.push_back(std::move(child));
        }
    }
    return true;
}

std::string escape_dsl_string(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        switch (c) {
            case '\\': out.append("\\\\"); break;
            case '"':  out.append("\\\""); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string build_css_selector(std::string_view tag,
                               const std::vector<std::string> &classes) {
    std::string sel(tag);
    for (const auto &cls : classes) {
        sel.push_back('.');
        sel.append(cls);
    }
    return sel;
}

void collect_dsl_steps(
    const CompiledModel &model,
    const SchemaNode &node,
    const std::string &rel_path,
    int sibling_nth,
    bool needs_nth,
    std::vector<std::string> &steps) {
    if (node.is_virtual_record) {
        for (size_t i = 0; i < node.children.size(); ++i) {
            const auto &ch = node.children[i];
            std::string child_sel = build_css_selector(ch.tag_name, ch.static_classes);
            collect_dsl_steps(model, ch, child_sel, static_cast<int>(i + 1), false, steps);
        }
        return;
    }

    std::string my_sel = rel_path;
    if (!my_sel.empty() && needs_nth && node.static_classes.empty()) {
        my_sel += ":nth-of-type(" + std::to_string(sibling_nth) + ")";
    }

    if (my_sel.empty()) {
        if (node.class_slot_id >= 0) {
            const auto &name = model.slots[static_cast<size_t>(node.class_slot_id)].name;
            steps.push_back("classes() -> \"" + escape_dsl_string(name) + "\"");
        }
        if (node.text_slot_id >= 0) {
            const auto &name = model.slots[static_cast<size_t>(node.text_slot_id)].name;
            steps.push_back("text | squish -> \"" + escape_dsl_string(name) + "\"");
        }
        for (const auto &[attr, sid] : node.dynamic_attrs) {
            if (sid >= 0) {
                const auto &name = model.slots[static_cast<size_t>(sid)].name;
                steps.push_back("@\"" + escape_dsl_string(attr) + "\" -> \"" +
                                escape_dsl_string(name) + "\"");
            }
        }
    } else if (node.is_repeating) {
        if (node.text_slot_id >= 0) {
            const auto &name = model.slots[static_cast<size_t>(node.text_slot_id)].name;
            steps.push_back("find_all(\"" + escape_dsl_string(my_sel) +
                            "\", Value.Text) | squish -> \"" + escape_dsl_string(name) + "\"");
        }
        for (const auto &[attr, sid] : node.dynamic_attrs) {
            if (sid >= 0) {
                const auto &name = model.slots[static_cast<size_t>(sid)].name;
                steps.push_back("find_all(\"" + escape_dsl_string(my_sel) +
                                "\", Value.Attribute, \"" + escape_dsl_string(attr) +
                                "\") -> \"" + escape_dsl_string(name) + "\"");
            }
        }
        if (node.text_slot_id < 0 && node.dynamic_attrs.empty() && !node.children.empty()) {
            // Repeating container with sub-fields
            for (const auto &ch : node.children) {
                const std::string sub_sel = my_sel + " > " + build_css_selector(ch.tag_name, ch.static_classes);
                if (ch.text_slot_id >= 0) {
                    const auto &name = model.slots[static_cast<size_t>(ch.text_slot_id)].name;
                    steps.push_back("find_all(\"" + escape_dsl_string(sub_sel) +
                                    "\", Value.Text) | squish -> \"" + escape_dsl_string(name) + "\"");
                }
            }
        }
        return;
    } else {
        if (node.text_slot_id >= 0) {
            const auto &name = model.slots[static_cast<size_t>(node.text_slot_id)].name;
            steps.push_back("find(\"" + escape_dsl_string(my_sel) +
                            "\", Value.Text) | squish -> \"" + escape_dsl_string(name) + "\"");
        }
        for (const auto &[attr, sid] : node.dynamic_attrs) {
            if (sid >= 0) {
                const auto &name = model.slots[static_cast<size_t>(sid)].name;
                steps.push_back("find(\"" + escape_dsl_string(my_sel) +
                                "\", Value.Attribute, \"" + escape_dsl_string(attr) +
                                "\") -> \"" + escape_dsl_string(name) + "\"");
            }
        }
    }

    // Count tag occurrences among children to emit :nth-of-type only when unclassed siblings collide
    std::unordered_map<std::string, int> tag_totals;
    for (const auto &ch : node.children) {
        tag_totals[ch.tag_name] += 1;
    }
    std::unordered_map<std::string, int> tag_seen;
    for (const auto &ch : node.children) {
        const int nth = ++tag_seen[ch.tag_name];
        const bool ambiguous = (tag_totals[ch.tag_name] > 1) && ch.static_classes.empty() && !ch.is_repeating;
        const std::string child_css = build_css_selector(ch.tag_name, ch.static_classes);
        const std::string next_path = my_sel.empty() ? child_css : (my_sel + " > " + child_css);
        collect_dsl_steps(model, ch, next_path, nth, ambiguous, steps);
    }
}

std::string u64_to_hex(uint64_t val) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(val));
    return std::string(buf, 16);
}

bool hex_to_u64(std::string_view hex, uint64_t &out) noexcept {
    if (hex.size() != 16) {
        return false;
    }
    uint64_t acc = 0;
    for (unsigned char c : hex) {
        uint64_t digit = 0;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = 10 + (c - 'a');
        } else if (c >= 'A' && c <= 'F') {
            digit = 10 + (c - 'A');
        } else {
            return false;
        }
        acc = (acc << 4) | digit;
    }
    out = acc;
    return true;
}

jsoncons::json build_canonical_rules_json(const CompiledModel &model) {
    jsoncons::json root(jsoncons::json_object_arg);
    root["version"] = 1;
    root["similarity_threshold"] = model.similarity_threshold;
    root["simhash_max_hamming"] = model.simhash_max_hamming;
    root["ignore_hashed_classes"] = model.ignore_hashed_classes;
    root["min_slot_entropy"] = model.min_slot_entropy;
    root["enable_wrapper_contraction"] = model.enable_wrapper_contraction;
    root["enable_weighted_stm"] = model.enable_weighted_stm;
    root["enable_landmark_anchoring"] = model.enable_landmark_anchoring;
    root["stride"] = model.stride;
    root["is_doc_root_fallback"] = model.is_doc_root_fallback;

    jsoncons::json cont(jsoncons::json_object_arg);
    cont["tag_name"] = model.container.tag_name;
    cont["static_classes"] = model.container.static_classes;

    jsoncons::json c_attrs(jsoncons::json_array_arg);
    for (const auto &[k, v] : model.container.static_attrs) {
        jsoncons::json p(jsoncons::json_object_arg);
        p["name"] = k;
        p["value"] = v;
        c_attrs.push_back(std::move(p));
    }
    cont["static_attrs"] = std::move(c_attrs);

    jsoncons::json apath(jsoncons::json_array_arg);
    for (const auto &st : model.container.anchor_path) {
        jsoncons::json s_obj(jsoncons::json_object_arg);
        s_obj["tag_name"] = st.tag_name;
        s_obj["required_classes"] = st.required_classes;
        s_obj["required_id"] = st.required_id;
        s_obj["sibling_index_fallback"] = st.sibling_index_fallback;
        apath.push_back(std::move(s_obj));
    }
    cont["anchor_path"] = std::move(apath);
    if (model.container.landmark.valid) {
        const auto &lm = model.container.landmark;
        jsoncons::json lm_j(jsoncons::json_object_arg);
        lm_j["tag_name"] = lm.tag_name;
        if (!lm.required_id.empty()) lm_j["required_id"] = lm.required_id;
        if (!lm.attr_name.empty()) lm_j["attr_name"] = lm.attr_name;
        if (!lm.attr_value.empty()) lm_j["attr_value"] = lm.attr_value;
        if (!lm.text.empty()) lm_j["text"] = lm.text;
        lm_j["lca_up_steps"] = lm.lca_up_steps;
        lm_j["down_tags"] = lm.down_tags;
        cont["landmark"] = std::move(lm_j);
    }
    root["container"] = std::move(cont);

    root["record_schema"] = serialize_schema_node(model.record_schema);

    jsoncons::json slots_arr(jsoncons::json_array_arg);
    for (const auto &sm : model.slots) {
        jsoncons::json s_obj(jsoncons::json_object_arg);
        s_obj["slot_id"] = sm.slot_id;
        s_obj["name"] = sm.name;
        s_obj["coverage"] = sm.coverage;
        s_obj["shannon_entropy"] = sm.shannon_entropy;
        s_obj["inferred_type"] = static_cast<uint8_t>(sm.inferred_type);
        s_obj["required"] = sm.required;
        slots_arr.push_back(std::move(s_obj));
    }
    root["slots"] = std::move(slots_arr);
    return root;
}

} // namespace

std::string compute_model_version_hash(const CompiledModel &model) {
    const jsoncons::json canonical = build_canonical_rules_json(model);
    std::string serialized;
    canonical.dump(serialized);
    return u64_to_hex(fnv1a_64(serialized));
}

std::string save_rules_json(const CompiledModel &model) {
    jsoncons::json root = build_canonical_rules_json(model);

    if (model.baseline.has_baseline) {
        jsoncons::json base(jsoncons::json_object_arg);
        base["centroid_simhash"] = u64_to_hex(model.baseline.centroid_simhash);
        base["train_doc_count"] = model.baseline.train_doc_count;
        base["train_record_count_min"] = model.baseline.train_record_count_min;
        base["train_record_count_max"] = model.baseline.train_record_count_max;
        base["train_record_count_total"] = model.baseline.train_record_count_total;
        root["baseline"] = std::move(base);
    }

    jsoncons::json meta(jsoncons::json_object_arg);
    meta["version_hash"] = model.metadata.version_hash.empty()
        ? compute_model_version_hash(model)
        : model.metadata.version_hash;
    if (!model.metadata.parent_version.empty()) {
        meta["parent_version"] = model.metadata.parent_version;
    }
    if (!model.metadata.slot_aliases.empty()) {
        jsoncons::json aliases(jsoncons::json_object_arg);
        for (const auto &[orig, bound] : model.metadata.slot_aliases) {
            aliases[orig] = bound;
        }
        meta["slot_aliases"] = std::move(aliases);
    }
    root["metadata"] = std::move(meta);

    std::string out;
    root.dump(out);
    return out;
}

std::unique_ptr<CompiledModel> load_rules_json(std::string_view rules_json) {
    if (rules_json.empty()) {
        return nullptr;
    }
    try {
        const jsoncons::json root = jsoncons::json::parse(rules_json);
        if (!root.is_object()) {
            return nullptr;
        }
        if (!root.contains("version") || !root["version"].is_number() ||
            root["version"].as<int>() != 1) {
            return nullptr;
        }
        if (!root.contains("container") || !root.contains("record_schema") ||
            !root.contains("slots") || !root["slots"].is_array()) {
            return nullptr;
        }

        auto model = std::make_unique<CompiledModel>();
        model->similarity_threshold = root.get_value_or<float>("similarity_threshold", 0.65f);
        if (root.contains("simhash_max_hamming")) {
            const auto &v = root["simhash_max_hamming"];
            if (!v.is_int64() && !v.is_uint64()) {
                return nullptr;
            }
            const int64_t val = v.as<int64_t>();
            if (val < 0 || val > 255) {
                return nullptr;
            }
            model->simhash_max_hamming = static_cast<uint8_t>(val);
        } else {
            model->simhash_max_hamming = 12;
        }
        model->ignore_hashed_classes = root.get_value_or<bool>("ignore_hashed_classes", true);
        model->min_slot_entropy = root.get_value_or<float>("min_slot_entropy", 0.05f);
        model->enable_wrapper_contraction = root.get_value_or<bool>("enable_wrapper_contraction", true);
        model->enable_weighted_stm = root.get_value_or<bool>("enable_weighted_stm", true);
        model->enable_landmark_anchoring = root.get_value_or<bool>("enable_landmark_anchoring", true);
        model->stride = root.get_value_or<uint32_t>("stride", 1);
        if (model->stride == 0) {
            return nullptr;
        }
        model->is_doc_root_fallback = root.get_value_or<bool>("is_doc_root_fallback", false);

        const auto &slots_j = root["slots"];
        for (const auto &el : slots_j.array_range()) {
            if (!el.is_object() || !el.contains("name") || !el["name"].is_string()) {
                return nullptr;
            }
            SlotMetrics sm;
            sm.slot_id = el.get_value_or<uint32_t>("slot_id", static_cast<uint32_t>(model->slots.size()));
            sm.name = el["name"].as<std::string>();
            if (sm.name.empty()) {
                return nullptr;
            }
            sm.coverage = el.get_value_or<float>("coverage", 0.0f);
            sm.shannon_entropy = el.get_value_or<float>("shannon_entropy", 0.0f);
            if (el.contains("inferred_type")) {
                const auto &v = el["inferred_type"];
                if (!v.is_int64() && !v.is_uint64()) {
                    return nullptr;
                }
                const int64_t val = v.as<int64_t>();
                if (val < 0 || val > static_cast<int64_t>(SlotType::CLASS_LIST)) {
                    return nullptr;
                }
                sm.inferred_type = static_cast<SlotType>(val);
            } else {
                sm.inferred_type = SlotType::TEXT;
            }
            if (el.contains("required")) {
                if (!el["required"].is_bool()) return nullptr;
                sm.required = el["required"].as<bool>();
            }
            model->slots.push_back(std::move(sm));
        }

        const auto &cont_j = root["container"];
        if (!cont_j.is_object() || !cont_j.contains("tag_name") || !cont_j["tag_name"].is_string()) {
            return nullptr;
        }
        model->container.tag_name = cont_j["tag_name"].as<std::string>();
        if (model->container.tag_name.empty()) {
            return nullptr;
        }
        if (cont_j.contains("static_classes")) {
            if (!cont_j["static_classes"].is_array()) return nullptr;
            for (const auto &el : cont_j["static_classes"].array_range()) {
                if (!el.is_string()) return nullptr;
                model->container.static_classes.push_back(el.as<std::string>());
            }
        }
        if (cont_j.contains("static_attrs")) {
            if (!cont_j["static_attrs"].is_array()) return nullptr;
            for (const auto &el : cont_j["static_attrs"].array_range()) {
                if (!el.is_object() || !el.contains("name") || !el.contains("value")) return nullptr;
                model->container.static_attrs.emplace_back(
                    el["name"].as<std::string>(),
                    el["value"].as<std::string>());
            }
        }
        if (cont_j.contains("anchor_path")) {
            if (!cont_j["anchor_path"].is_array()) return nullptr;
            for (const auto &el : cont_j["anchor_path"].array_range()) {
                if (!el.is_object() || !el.contains("tag_name")) return nullptr;
                AnchorStep st;
                st.tag_name = el["tag_name"].as<std::string>();
                st.required_id = el.get_value_or<std::string>("required_id", "");
                st.sibling_index_fallback = el.get_value_or<int32_t>("sibling_index_fallback", -1);
                if (el.contains("required_classes") && el["required_classes"].is_array()) {
                    for (const auto &rc : el["required_classes"].array_range()) {
                        if (!rc.is_string()) return nullptr;
                        st.required_classes.push_back(rc.as<std::string>());
                    }
                }
                model->container.anchor_path.push_back(std::move(st));
            }
        }
        if (cont_j.contains("landmark") && cont_j["landmark"].is_object()) {
            const auto &lm_j = cont_j["landmark"];
            LandmarkAnchor lm;
            lm.tag_name = lm_j.get_value_or<std::string>("tag_name", "");
            lm.required_id = lm_j.get_value_or<std::string>("required_id", "");
            lm.attr_name = lm_j.get_value_or<std::string>("attr_name", "");
            lm.attr_value = lm_j.get_value_or<std::string>("attr_value", "");
            lm.text = lm_j.get_value_or<std::string>("text", "");
            lm.lca_up_steps = lm_j.get_value_or<uint32_t>("lca_up_steps", 0);
            if (lm_j.contains("down_tags") && lm_j["down_tags"].is_array()) {
                for (const auto &dt : lm_j["down_tags"].array_range()) {
                    if (dt.is_string()) lm.down_tags.push_back(dt.as<std::string>());
                }
            }
            lm.valid = !lm.tag_name.empty() && (!lm.text.empty() || !lm.attr_value.empty());
            model->container.landmark = std::move(lm);
        }

        if (!deserialize_schema_node(root["record_schema"], model->slots.size(), model->record_schema)) {
            return nullptr;
        }

        if (root.contains("baseline")) {
            const auto &base_j = root["baseline"];
            if (!base_j.is_object()) return nullptr;
            if (!base_j.contains("centroid_simhash") || !base_j["centroid_simhash"].is_string()) {
                return nullptr;
            }
            uint64_t centroid = 0;
            if (!hex_to_u64(base_j["centroid_simhash"].as<std::string>(), centroid)) {
                return nullptr;
            }
            model->baseline.centroid_simhash = centroid;
            model->baseline.train_doc_count = base_j.get_value_or<uint32_t>("train_doc_count", 0);
            model->baseline.train_record_count_min = base_j.get_value_or<uint32_t>("train_record_count_min", 0);
            model->baseline.train_record_count_max = base_j.get_value_or<uint32_t>("train_record_count_max", 0);
            model->baseline.train_record_count_total = base_j.get_value_or<uint32_t>("train_record_count_total", 0);
            model->baseline.has_baseline = true;
        }

        if (root.contains("metadata")) {
            const auto &meta_j = root["metadata"];
            if (!meta_j.is_object()) return nullptr;
            if (meta_j.contains("version_hash")) {
                if (!meta_j["version_hash"].is_string()) return nullptr;
                model->metadata.version_hash = meta_j["version_hash"].as<std::string>();
            }
            if (meta_j.contains("parent_version")) {
                if (!meta_j["parent_version"].is_string()) return nullptr;
                model->metadata.parent_version = meta_j["parent_version"].as<std::string>();
            }
            if (meta_j.contains("slot_aliases")) {
                const auto &aliases_j = meta_j["slot_aliases"];
                if (!aliases_j.is_object()) return nullptr;
                for (const auto &kv : aliases_j.object_range()) {
                    if (!kv.value().is_string()) return nullptr;
                    model->metadata.slot_aliases.emplace_back(
                        std::string(kv.key()), kv.value().as<std::string>());
                }
            }
        }
        if (model->metadata.version_hash.empty()) {
            model->metadata.version_hash = compute_model_version_hash(*model);
        }
        return model;
    } catch (...) {
        return nullptr;
    }
}

std::unique_ptr<CompiledModel> bind_slots(const CompiledModel &model, std::string_view mapping_json) {
    if (mapping_json.empty()) {
        return nullptr;
    }
    try {
        const jsoncons::json doc = jsoncons::json::parse(mapping_json);
        if (!doc.is_object()) {
            return nullptr;
        }

        auto cloned = std::make_unique<CompiledModel>(model);
        const std::string orig_version = model.metadata.version_hash.empty()
            ? compute_model_version_hash(model)
            : model.metadata.version_hash;

        auto find_slot_index = [&](std::string_view key) -> size_t {
            std::string_view cur = key;
            for (size_t hop = 0; hop <= cloned->metadata.slot_aliases.size(); ++hop) {
                for (size_t i = 0; i < cloned->slots.size(); ++i) {
                    if (cloned->slots[i].name == cur) {
                        return i;
                    }
                }
                bool advanced = false;
                for (const auto &[orig, bound] : cloned->metadata.slot_aliases) {
                    if (orig == cur) {
                        cur = bound;
                        advanced = true;
                        break;
                    }
                }
                if (!advanced) {
                    break;
                }
            }
            return cloned->slots.size();
        };

        std::unordered_map<size_t, std::string> pending_renames;
        if (doc.contains("rename")) {
            const auto &ren = doc["rename"];
            if (!ren.is_object()) {
                return nullptr;
            }
            for (const auto &kv : ren.object_range()) {
                if (!kv.value().is_string()) {
                    return nullptr;
                }
                const std::string target = kv.value().as<std::string>();
                if (target.empty()) {
                    return nullptr;
                }
                const size_t idx = find_slot_index(kv.key());
                if (idx >= cloned->slots.size()) {
                    return nullptr;
                }
                pending_renames[idx] = target;
            }
        }

        // Verify post-rename slot names are unique
        std::unordered_set<std::string> final_names;
        final_names.reserve(cloned->slots.size());
        for (size_t i = 0; i < cloned->slots.size(); ++i) {
            auto it = pending_renames.find(i);
            const std::string &effective = (it != pending_renames.end()) ? it->second : cloned->slots[i].name;
            if (!final_names.insert(effective).second) {
                return nullptr;
            }
        }

        std::vector<std::pair<size_t, bool>> pending_flags;
        auto collect_required_flag = [&](const char *field, bool flag_val) -> bool {
            if (!doc.contains(field)) {
                return true;
            }
            const auto &arr = doc[field];
            if (!arr.is_array()) {
                return false;
            }
            for (const auto &el : arr.array_range()) {
                if (!el.is_string()) {
                    return false;
                }
                const std::string key = el.as<std::string>();
                size_t idx = find_slot_index(key);
                if (idx >= cloned->slots.size()) {
                    for (const auto &[r_idx, r_target] : pending_renames) {
                        if (r_target == key) {
                            idx = r_idx;
                            break;
                        }
                    }
                }
                if (idx >= cloned->slots.size()) {
                    return false;
                }
                pending_flags.emplace_back(idx, flag_val);
            }
            return true;
        };

        if (!collect_required_flag("required", true) || !collect_required_flag("optional", false)) {
            return nullptr;
        }

        for (const auto &[idx, target] : pending_renames) {
            const std::string old_name = cloned->slots[idx].name;
            if (old_name != target) {
                cloned->slots[idx].name = target;
                cloned->metadata.slot_aliases.emplace_back(old_name, target);
            }
        }

        for (const auto &[idx, flag_val] : pending_flags) {
            cloned->slots[idx].required = flag_val;
        }

        cloned->metadata.parent_version = orig_version;
        cloned->metadata.version_hash = compute_model_version_hash(*cloned);
        return cloned;
    } catch (...) {
        return nullptr;
    }
}

std::string export_xsel2_spec(const CompiledModel &model) {
    std::string container_sel = build_css_selector(model.container.tag_name, model.container.static_classes);
    std::string root_sel;
    if (model.is_doc_root_fallback || model.record_schema.is_virtual_record) {
        root_sel = container_sel;
    } else {
        const std::string rec_sel = build_css_selector(
            model.record_schema.tag_name, model.record_schema.static_classes);
        if (container_sel == "body" || container_sel == "html" || container_sel.empty()) {
            root_sel = rec_sel;
        } else {
            root_sel = container_sel + " > " + rec_sel;
        }
    }

    std::vector<std::string> steps;
    collect_dsl_steps(model, model.record_schema, "", 1, false, steps);

    std::ostringstream out;
    out << "// Generated by eidos\n";
    out << "eidos_scraper = Scraper()\n";
    out << "  | $(\"" << escape_dsl_string(root_sel) << "\", \"records\") {\n";
    for (size_t i = 0; i < steps.size(); ++i) {
        out << "      " << (i == 0 ? "  " : "| ") << steps[i] << "\n";
    }
    out << "    }\n";
    return out.str();
}

} // namespace eidos
