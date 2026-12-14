#include "rule_compiler.hpp"

#include <jsoncons/json.hpp>

#include <sstream>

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
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        out.push_back(c);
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

} // namespace

std::string save_rules_json(const CompiledModel &model) {
    jsoncons::json root(jsoncons::json_object_arg);
    root["version"] = 1;
    root["similarity_threshold"] = model.similarity_threshold;
    root["simhash_max_hamming"] = model.simhash_max_hamming;
    root["ignore_hashed_classes"] = model.ignore_hashed_classes;
    root["min_slot_entropy"] = model.min_slot_entropy;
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
        slots_arr.push_back(std::move(s_obj));
    }
    root["slots"] = std::move(slots_arr);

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
        model->simhash_max_hamming = root.get_value_or<uint8_t>("simhash_max_hamming", 12);
        model->ignore_hashed_classes = root.get_value_or<bool>("ignore_hashed_classes", true);
        model->min_slot_entropy = root.get_value_or<float>("min_slot_entropy", 0.05f);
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
            sm.inferred_type = static_cast<SlotType>(el.get_value_or<uint8_t>("inferred_type", 0));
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

        if (!deserialize_schema_node(root["record_schema"], model->slots.size(), model->record_schema)) {
            return nullptr;
        }
        return model;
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
