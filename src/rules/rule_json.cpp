#include "rule_compiler.hpp"
#include "common/hex_utils.hpp"
#include "fingerprint.hpp"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "css/css_internal.hpp"
#endif

#include <jsoncons/json.hpp>

#include <string>
#include <string_view>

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
    if (n.is_disjunction) {
        obj["is_disjunction"] = true;
    }
    if (n.unordered_children) {
        obj["unordered_children"] = true;
    }
    obj["text_slot_id"] = n.text_slot_id;
    obj["class_slot_id"] = n.class_slot_id;
    obj["static_text"] = n.static_text;
    if (!n.text_prefix_strip.empty()) {
        obj["text_prefix_strip"] = n.text_prefix_strip;
    }
    if (!n.text_suffix_strip.empty()) {
        obj["text_suffix_strip"] = n.text_suffix_strip;
    }
    if (!n.region_ref.empty()) {
        obj["region_ref"] = n.region_ref;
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
    if (!n.variants.empty()) {
        jsoncons::json vars(jsoncons::json_array_arg);
        for (const auto &v : n.variants) {
            vars.push_back(serialize_schema_node(v));
        }
        obj["variants"] = std::move(vars);
    }
    return obj;
}

bool deserialize_schema_node(
    const jsoncons::json &obj,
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
    out.is_disjunction = obj.get_value_or<bool>("is_disjunction", false);
    out.unordered_children = obj.get_value_or<bool>("unordered_children", false);
    out.text_slot_id = obj.get_value_or<int32_t>("text_slot_id", -1);
    out.class_slot_id = obj.get_value_or<int32_t>("class_slot_id", -1);
    out.static_text = obj.get_value_or<std::string>("static_text", "");
    out.text_prefix_strip = obj.get_value_or<std::string>("text_prefix_strip", "");
    out.text_suffix_strip = obj.get_value_or<std::string>("text_suffix_strip", "");
    out.region_ref = obj.get_value_or<std::string>("region_ref", "");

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
    if (obj.contains("variants")) {
        if (!obj["variants"].is_array()) return false;
        for (const auto &el : obj["variants"].array_range()) {
            SchemaNode v;
            if (!deserialize_schema_node(el, slot_count, v)) {
                return false;
            }
            out.variants.push_back(std::move(v));
        }
    }
    return true;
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
    if (model.enable_apted_alignment) {
        root["enable_apted_alignment"] = true;
    }
    if (model.enable_disjunctive_schemas) {
        root["enable_disjunctive_schemas"] = true;
    }
    if (model.enable_unordered_sibling_alignment) {
        root["enable_unordered_sibling_alignment"] = true;
    }
    if (model.apted_max_nodes != 512) {
        root["apted_max_nodes"] = model.apted_max_nodes;
    }
    if (model.enable_robust_locators) {
        root["enable_robust_locators"] = true;
    }
    if (model.enable_bipartite_slot_matching) {
        root["enable_bipartite_slot_matching"] = true;
    }
    if (model.enable_sais_suffix_array) {
        root["enable_sais_suffix_array"] = true;
    }
    if (model.enable_hdbscan_clustering) {
        root["enable_hdbscan_clustering"] = true;
    }
    if (model.enable_multipage_exalg_trinity) {
        root["enable_multipage_exalg_trinity"] = true;
    }
    if (model.enable_cetd_boilerplate_removal) {
        root["enable_cetd_boilerplate_removal"] = true;
    }
    root["stride"] = model.stride;
    root["is_doc_root_fallback"] = model.is_doc_root_fallback;
    if (!model.region_name.empty()) {
        root["region_name"] = model.region_name;
    }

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
    if (!model.container.robust_locators.empty()) {
        jsoncons::json rlocs(jsoncons::json_array_arg);
        for (const auto &rl : model.container.robust_locators) {
            jsoncons::json rj(jsoncons::json_object_arg);
            if (!rl.tag_name.empty()) rj["tag_name"] = rl.tag_name;
            if (!rl.required_id.empty()) rj["required_id"] = rl.required_id;
            if (!rl.required_classes.empty()) rj["required_classes"] = rl.required_classes;
            if (!rl.stable_attrs.empty()) {
                jsoncons::json sa(jsoncons::json_array_arg);
                for (const auto &[ak, av] : rl.stable_attrs) {
                    jsoncons::json p(jsoncons::json_object_arg);
                    p["name"] = ak;
                    p["value"] = av;
                    sa.push_back(std::move(p));
                }
                rj["stable_attrs"] = std::move(sa);
            }
            if (!rl.landmark_text.empty()) rj["landmark_text"] = rl.landmark_text;
            if (rl.nth_of_type > 0) rj["nth_of_type"] = rl.nth_of_type;
            rj["specificity_score"] = rl.specificity_score;
            rlocs.push_back(std::move(rj));
        }
        cont["robust_locators"] = std::move(rlocs);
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
    if (!model.regions.empty()) {
        jsoncons::json regs(jsoncons::json_array_arg);
        for (const auto &reg : model.regions) {
            regs.push_back(build_canonical_rules_json(reg));
        }
        root["regions"] = std::move(regs);
    }
    return root;
}

jsoncons::json build_full_rules_json(const CompiledModel &model) {
    jsoncons::json root = build_canonical_rules_json(model);

    if (model.baseline.has_baseline) {
        jsoncons::json base(jsoncons::json_object_arg);
        base["centroid_simhash"] = common::u64_to_hex(model.baseline.centroid_simhash);
        base["train_doc_count"] = model.baseline.train_doc_count;
        base["train_record_count_min"] = model.baseline.train_record_count_min;
        base["train_record_count_max"] = model.baseline.train_record_count_max;
        base["train_record_count_total"] = model.baseline.train_record_count_total;
        root["baseline"] = std::move(base);
    }

    if (!model.regions.empty()) {
        jsoncons::json regs(jsoncons::json_array_arg);
        for (const auto &reg : model.regions) {
            regs.push_back(build_full_rules_json(reg));
        }
        root["regions"] = std::move(regs);
    }

    jsoncons::json meta(jsoncons::json_object_arg);
    meta["version_hash"] = model.metadata.version_hash.empty()
        ? common::u64_to_hex(0)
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
    if (model.enable_iterative_full_page) {
        root["enable_iterative_full_page"] = true;
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    if (model.enable_css_canonicalization) {
        jsoncons::json css_j(jsoncons::json_object_arg);
        css_j["enabled"] = true;
        jsoncons::json cfg_j(jsoncons::json_object_arg);
        cfg_j["min_prop_jaccard"] = model.css_config.min_prop_jaccard;
        cfg_j["max_simhash_hamming"] = model.css_config.max_simhash_hamming;
        cfg_j["include_inline_styles"] = model.css_config.include_inline_styles;
        cfg_j["resolve_local_links"] = model.css_config.resolve_local_links;
        if (!model.css_config.base_dir.empty()) {
            cfg_j["base_dir"] = model.css_config.base_dir;
        }
        cfg_j["detect_minified"] = model.css_config.detect_minified;
        css_j["config"] = std::move(cfg_j);
        css_j["store"] = css::detail::css_store_to_json(model.css_store);
        root["css_canonicalization"] = std::move(css_j);
    }
#endif
    return root;
}

std::unique_ptr<CompiledModel> parse_rules_json_object(const jsoncons::json &root);

} // namespace

std::string compute_model_version_hash(const CompiledModel &model) {
    const jsoncons::json canonical = build_canonical_rules_json(model);
    std::string serialized;
    canonical.dump(serialized);
    return common::u64_to_hex(fnv1a_64(serialized));
}

std::string save_rules_json(const CompiledModel &model) {
    jsoncons::json root = build_full_rules_json(model);
    if (model.metadata.version_hash.empty()) {
        root["metadata"]["version_hash"] = compute_model_version_hash(model);
    }
    std::string out;
    root.dump(out);
    return out;
}

namespace {

std::unique_ptr<CompiledModel> parse_rules_json_object(const jsoncons::json &root) {
    try {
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
        model->enable_apted_alignment = root.get_value_or<bool>("enable_apted_alignment", false);
        model->enable_disjunctive_schemas = root.get_value_or<bool>("enable_disjunctive_schemas", false);
        model->enable_unordered_sibling_alignment = root.get_value_or<bool>("enable_unordered_sibling_alignment", false);
        model->apted_max_nodes = root.get_value_or<uint32_t>("apted_max_nodes", 512);
        model->enable_robust_locators = root.get_value_or<bool>("enable_robust_locators", false);
        model->enable_bipartite_slot_matching = root.get_value_or<bool>("enable_bipartite_slot_matching", false);
        model->enable_sais_suffix_array = root.get_value_or<bool>("enable_sais_suffix_array", false);
        model->enable_hdbscan_clustering = root.get_value_or<bool>("enable_hdbscan_clustering", false);
        model->enable_multipage_exalg_trinity = root.get_value_or<bool>("enable_multipage_exalg_trinity", false);
        model->enable_cetd_boilerplate_removal = root.get_value_or<bool>("enable_cetd_boilerplate_removal", false);
        model->stride = root.get_value_or<uint32_t>("stride", 1);
        if (model->stride == 0) {
            return nullptr;
        }
        model->is_doc_root_fallback = root.get_value_or<bool>("is_doc_root_fallback", false);
        model->region_name = root.get_value_or<std::string>("region_name", "");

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
                if (val < 0 || val >= static_cast<int64_t>(kSlotTypeCount)) {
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
        if (cont_j.contains("robust_locators") && cont_j["robust_locators"].is_array()) {
            for (const auto &rj : cont_j["robust_locators"].array_range()) {
                if (!rj.is_object()) continue;
                RobustLocatorCandidate rl;
                rl.tag_name = rj.get_value_or<std::string>("tag_name", "");
                rl.required_id = rj.get_value_or<std::string>("required_id", "");
                if (rj.contains("required_classes") && rj["required_classes"].is_array()) {
                    for (const auto &rc : rj["required_classes"].array_range()) {
                        if (rc.is_string()) rl.required_classes.push_back(rc.as<std::string>());
                    }
                }
                if (rj.contains("stable_attrs") && rj["stable_attrs"].is_array()) {
                    for (const auto &sa : rj["stable_attrs"].array_range()) {
                        if (sa.is_object() && sa.contains("name") && sa.contains("value")) {
                            rl.stable_attrs.emplace_back(sa["name"].as<std::string>(), sa["value"].as<std::string>());
                        }
                    }
                }
                rl.landmark_text = rj.get_value_or<std::string>("landmark_text", "");
                rl.nth_of_type = rj.get_value_or<int32_t>("nth_of_type", -1);
                rl.specificity_score = rj.get_value_or<uint32_t>("specificity_score", 0);
                model->container.robust_locators.push_back(std::move(rl));
            }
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
        if (root.contains("regions")) {
            if (!root["regions"].is_array()) return nullptr;
            for (const auto &reg_j : root["regions"].array_range()) {
                auto reg = parse_rules_json_object(reg_j);
                if (!reg) return nullptr;
                model->regions.push_back(std::move(*reg));
            }
        }
        model->enable_iterative_full_page = root.get_value_or<bool>("enable_iterative_full_page", false);
#ifdef EIDOS_HAS_CSS_SIGNATURES
        if (root.contains("css_canonicalization") && root["css_canonicalization"].is_object()) {
            const auto &css_j = root["css_canonicalization"];
            model->enable_css_canonicalization = css_j.get_value_or<bool>("enabled", false);
            if (css_j.contains("config") && css_j["config"].is_object()) {
                const auto &cfg_j = css_j["config"];
                model->css_config.min_prop_jaccard =
                    cfg_j.get_value_or<float>("min_prop_jaccard", 0.75f);
                model->css_config.max_simhash_hamming =
                    cfg_j.get_value_or<uint8_t>("max_simhash_hamming", 14);
                model->css_config.include_inline_styles =
                    cfg_j.get_value_or<bool>("include_inline_styles", true);
                model->css_config.resolve_local_links =
                    cfg_j.get_value_or<bool>("resolve_local_links", false);
                model->css_config.base_dir =
                    cfg_j.get_value_or<std::string>("base_dir", "");
                model->css_config.detect_minified =
                    cfg_j.get_value_or<bool>("detect_minified", true);
            }
            if (css_j.contains("store") && css_j["store"].is_object()) {
                if (!css::detail::css_store_from_json(css_j["store"], model->css_store)) {
                    return nullptr;
                }
            }
        }
#endif
        if (model->metadata.version_hash.empty()) {
            model->metadata.version_hash = compute_model_version_hash(*model);
        }
        return model;
    } catch (...) {
        return nullptr;
    }
}

} // namespace

std::unique_ptr<CompiledModel> load_rules_json(std::string_view rules_json) {
    if (rules_json.empty()) {
        return nullptr;
    }
    try {
        const jsoncons::json root = jsoncons::json::parse(rules_json);
        return parse_rules_json_object(root);
    } catch (...) {
        return nullptr;
    }
}

} // namespace eidos
