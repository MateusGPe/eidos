#include "rule_compiler.hpp"

#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace eidos {
namespace {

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

std::string build_css_selector(
    std::string_view tag,
    const std::vector<std::string> &classes) {
    std::string sel(tag);
    for (const auto &cls : classes) {
        if (cls.starts_with("eidos-css:")) {
            continue;
        }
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
