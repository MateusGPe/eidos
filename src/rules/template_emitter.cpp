#include "template_emitter.hpp"

#include "common/html_tags.hpp"

#include <sstream>
#include <string_view>

namespace eidos {
namespace {

std::string escape_html(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': out.append("&amp;"); break;
            case '<': out.append("&lt;"); break;
            case '>': out.append("&gt;"); break;
            case '"': out.append("&quot;"); break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

std::string var_expr(std::string_view prefix, std::string_view name, bool is_jinja2) {
    if (!is_jinja2) {
        return std::string(name);
    }
    if (prefix.empty()) {
        return std::string(name);
    }
    return std::string(prefix) + "." + std::string(name);
}

std::string find_first_slot_name(const CompiledModel &model, const SchemaNode &node) {
    if (node.text_slot_id >= 0) {
        return model.slots[static_cast<size_t>(node.text_slot_id)].name;
    }
    for (const auto &[_, sid] : node.dynamic_attrs) {
        if (sid >= 0) {
            return model.slots[static_cast<size_t>(sid)].name;
        }
    }
    if (node.class_slot_id >= 0) {
        return model.slots[static_cast<size_t>(node.class_slot_id)].name;
    }
    for (const auto &ch : node.children) {
        std::string sub = find_first_slot_name(model, ch);
        if (!sub.empty()) {
            return sub;
        }
    }
    return {};
}

bool is_single_text_repeating(const SchemaNode &s) noexcept {
    return s.text_slot_id >= 0 && s.class_slot_id < 0 &&
           s.dynamic_attrs.empty() && s.children.empty();
}

bool is_single_attr_repeating(const SchemaNode &s) noexcept {
    return s.text_slot_id < 0 && s.class_slot_id < 0 &&
           s.dynamic_attrs.size() == 1 && s.children.empty();
}

std::string repeating_array_key(const CompiledModel &model,
                                const SchemaNode &s,
                                const SchemaNode *parent) {
    if (s.text_slot_id >= 0) {
        return model.slots[static_cast<size_t>(s.text_slot_id)].name;
    }
    if (s.dynamic_attrs.size() == 1) {
        return model.slots[static_cast<size_t>(s.dynamic_attrs[0].second)].name;
    }
    if (parent != nullptr && !parent->static_classes.empty()) {
        return parent->static_classes.back();
    }
    if (!s.static_classes.empty()) {
        return s.static_classes.back() + "_items";
    }
    return s.tag_name + "_items";
}

void write_indent(std::ostringstream &out, int indent) {
    for (int i = 0; i < indent; ++i) {
        out << "  ";
    }
}

void emit_open_tag(
    std::ostringstream &out,
    const CompiledModel &model,
    const SchemaNode &node,
    std::string_view var_prefix,
    bool is_jinja2,
    std::string_view single_attr_loop_var) {
    out << "<" << node.tag_name;

    if (!node.static_classes.empty() || node.class_slot_id >= 0) {
        std::string static_joined;
        for (size_t i = 0; i < node.static_classes.size(); ++i) {
            if (i > 0) static_joined.push_back(' ');
            static_joined.append(node.static_classes[i]);
        }

        if (!static_joined.empty() && node.class_slot_id >= 0) {
            const std::string &cname = model.slots[static_cast<size_t>(node.class_slot_id)].name;
            const std::string expr = var_expr(var_prefix, cname, is_jinja2);
            out << " class=\"" << escape_html(static_joined);
            if (is_jinja2) {
                out << "{% if " << expr << " %} {{ " << expr << " }}{% endif %}";
            } else {
                out << "{{#" << cname << "}} {{.}}{{/" << cname << "}}";
            }
            out << "\"";
        } else if (!static_joined.empty()) {
            out << " class=\"" << escape_html(static_joined) << "\"";
        } else {
            const std::string &cname = model.slots[static_cast<size_t>(node.class_slot_id)].name;
            const std::string expr = var_expr(var_prefix, cname, is_jinja2);
            if (is_jinja2) {
                out << "{% if " << expr << " %} class=\"{{ " << expr << " }}\"{% endif %}";
            } else {
                out << "{{#" << cname << "}} class=\"{{.}}\"{{/" << cname << "}}";
            }
        }
    }

    for (const auto &[k, v] : node.static_attrs) {
        out << " " << k << "=\"" << escape_html(v) << "\"";
    }

    for (const auto &[attr_name, sid] : node.dynamic_attrs) {
        if (sid < 0) continue;
        if (!single_attr_loop_var.empty()) {
            out << " " << attr_name << "=\"{{ " << single_attr_loop_var << " }}\"";
            continue;
        }
        const std::string &aname = model.slots[static_cast<size_t>(sid)].name;
        const std::string expr = var_expr(var_prefix, aname, is_jinja2);
        if (is_jinja2) {
            out << "{% if " << expr << " %} " << attr_name << "=\"{{ " << expr << " }}\"{% endif %}";
        } else {
            out << "{{#" << aname << "}} " << attr_name << "=\"{{.}}\"{{/" << aname << "}}";
        }
    }

    out << ">";
}

std::string sanitize_region_ident(std::string_view name) {
    std::string out;
    out.reserve(name.size());
    for (unsigned char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? std::string("region") : out;
}

const CompiledModel *find_region_by_name(
    const CompiledModel &root_model,
    std::string_view name) noexcept {
    for (const auto &reg : root_model.regions) {
        if (reg.region_name == name) {
            return &reg;
        }
    }
    return nullptr;
}

void emit_schema_node(
    std::ostringstream &out,
    const CompiledModel &root_model,
    const CompiledModel &model,
    const SchemaNode &node,
    const SchemaNode *parent,
    std::string_view var_prefix,
    bool is_jinja2,
    int indent);

void emit_node_element(
    std::ostringstream &out,
    const CompiledModel &model,
    const SchemaNode &node,
    std::string_view var_prefix,
    bool is_jinja2,
    int indent,
    std::string_view scalar_text_var = {},
    std::string_view scalar_attr_var = {}) {
    write_indent(out, indent);
    emit_open_tag(out, model, node, var_prefix, is_jinja2, scalar_attr_var);

    if (common::is_void_tag(node.tag_name)) {
        out << "\n";
        return;
    }

    if (!scalar_text_var.empty()) {
        if (is_jinja2) {
            out << "{{ " << scalar_text_var << " }}";
        } else {
            out << "{{.}}";
        }
        out << "</" << node.tag_name << ">\n";
        return;
    }

    if (node.children.empty()) {
        if (node.text_slot_id >= 0) {
            const std::string &tname = model.slots[static_cast<size_t>(node.text_slot_id)].name;
            const std::string expr = var_expr(var_prefix, tname, is_jinja2);
            if (is_jinja2) {
                out << "{{ " << expr << " }}";
            } else {
                out << "{{" << tname << "}}";
            }
        } else if (!node.static_text.empty()) {
            out << escape_html(node.static_text);
        }
        out << "</" << node.tag_name << ">\n";
        return;
    }

    out << "\n";
    if (node.text_slot_id >= 0) {
        const std::string &tname = model.slots[static_cast<size_t>(node.text_slot_id)].name;
        const std::string expr = var_expr(var_prefix, tname, is_jinja2);
        write_indent(out, indent + 1);
        if (is_jinja2) {
            out << "{{ " << expr << " }}\n";
        } else {
            out << "{{" << tname << "}}\n";
        }
    } else if (!node.static_text.empty()) {
        write_indent(out, indent + 1);
        out << escape_html(node.static_text) << "\n";
    }

    for (const auto &ch : node.children) {
        emit_schema_node(out, model, model, ch, &node, var_prefix, is_jinja2, indent + 1);
    }

    write_indent(out, indent);
    out << "</" << node.tag_name << ">\n";
}

void emit_region_container(
    std::ostringstream &out,
    const CompiledModel &root_model,
    const CompiledModel &reg,
    bool is_jinja2,
    int indent) {
    const std::string reg_key = "regions." + sanitize_region_ident(reg.region_name);
    write_indent(out, indent);
    out << "<" << reg.container.tag_name;
    if (!reg.container.static_classes.empty()) {
        out << " class=\"";
        for (size_t i = 0; i < reg.container.static_classes.size(); ++i) {
            if (i > 0) out << " ";
            out << escape_html(reg.container.static_classes[i]);
        }
        out << "\"";
    }
    for (const auto &[k, v] : reg.container.static_attrs) {
        out << " " << k << "=\"" << escape_html(v) << "\"";
    }
    out << ">\n";

    write_indent(out, indent + 1);
    if (is_jinja2) {
        out << "{% for item in " << reg_key << " %}\n";
    } else {
        out << "{{" << "#" << reg_key << "}}\n";
    }

    emit_schema_node(out, root_model, reg, reg.record_schema, nullptr, "item", is_jinja2, indent + 2);

    write_indent(out, indent + 1);
    if (is_jinja2) {
        out << "{% endfor %}\n";
    } else {
        out << "{{/" << reg_key << "}}\n";
    }

    write_indent(out, indent);
    out << "</" << reg.container.tag_name << ">\n";
}

void emit_schema_node(
    std::ostringstream &out,
    const CompiledModel &root_model,
    const CompiledModel &model,
    const SchemaNode &node,
    const SchemaNode *parent,
    std::string_view var_prefix,
    bool is_jinja2,
    int indent) {
    if (root_model.enable_iterative_full_page && !node.region_ref.empty()) {
        if (const CompiledModel *reg = find_region_by_name(root_model, node.region_ref)) {
            emit_region_container(out, root_model, *reg, is_jinja2, indent);
            return;
        }
    }

    if (node.is_disjunction && !node.variants.empty()) {
        for (size_t vi = 0; vi < node.variants.size(); ++vi) {
            const auto &v = node.variants[vi];
            std::string cond = find_first_slot_name(model, v);
            if (cond.empty()) {
                cond = "variant_" + std::to_string(vi);
            }
            const std::string expr = var_expr(var_prefix, cond, is_jinja2);
            write_indent(out, indent);
            if (is_jinja2) {
                out << (vi == 0 ? "{% if " : "{% elif ") << expr << " is defined %}\n";
            } else {
                out << "{{#" << cond << "}}\n";
            }
            emit_schema_node(out, root_model, model, v, parent, var_prefix, is_jinja2, indent + 1);
            if (!is_jinja2) {
                write_indent(out, indent);
                out << "{{/" << cond << "}}\n";
            }
        }
        if (is_jinja2) {
            write_indent(out, indent);
            out << "{% endif %}\n";
        }
        return;
    }

    if (node.is_virtual_record) {
        for (const auto &ch : node.children) {
            emit_schema_node(out, root_model, model, ch, &node, var_prefix, is_jinja2, indent);
        }
        return;
    }

    if (node.is_repeating) {
        const std::string arr_key = repeating_array_key(model, node, parent);
        const std::string arr_expr = var_expr(var_prefix, arr_key, is_jinja2);
        write_indent(out, indent);
        if (is_jinja2) {
            out << "{% for sub in " << arr_expr << " %}\n";
        } else {
            out << "{{#" << arr_key << "}}\n";
        }

        if (is_single_text_repeating(node)) {
            emit_node_element(out, model, node, "sub", is_jinja2, indent + 1, "sub", {});
        } else if (is_single_attr_repeating(node)) {
            emit_node_element(out, model, node, "sub", is_jinja2, indent + 1, {}, is_jinja2 ? "sub" : ".");
        } else {
            emit_node_element(out, model, node, "sub", is_jinja2, indent + 1);
        }

        write_indent(out, indent);
        if (is_jinja2) {
            out << "{% endfor %}\n";
        } else {
            out << "{{/" << arr_key << "}}\n";
        }
        return;
    }

    std::string cond_key;
    if (node.is_optional) {
        cond_key = find_first_slot_name(model, node);
    }

    if (node.is_optional && !cond_key.empty()) {
        const std::string cond_expr = var_expr(var_prefix, cond_key, is_jinja2);
        write_indent(out, indent);
        if (is_jinja2) {
            out << "{% if " << cond_expr << " %}\n";
        } else {
            out << "{{#" << cond_key << "}}\n";
        }
        emit_node_element(out, model, node, var_prefix, is_jinja2, indent + 1);
        write_indent(out, indent);
        if (is_jinja2) {
            out << "{% endif %}\n";
        } else {
            out << "{{/" << cond_key << "}}\n";
        }
        return;
    }

    emit_node_element(out, model, node, var_prefix, is_jinja2, indent);
}

} // namespace

std::string emit_template(
    const CompiledModel &model,
    eidos_template_dialect_t dialect) {
    const bool is_jinja2 = (dialect == EIDOS_TEMPLATE_JINJA2);
    std::ostringstream out;

    if (model.is_doc_root_fallback) {
        if (is_jinja2) {
            out << "{% for item in records %}\n";
        } else {
            out << "{{#records}}\n";
        }
        emit_schema_node(out, model, model, model.record_schema, nullptr, "item", is_jinja2, 1);
        if (is_jinja2) {
            out << "{% endfor %}\n";
        } else {
            out << "{{/records}}\n";
        }
        return out.str();
    }

    const bool wrap_table = common::is_table_section_tag(model.container.tag_name);

    int base_indent = 0;
    if (wrap_table) {
        out << "<table>\n";
        base_indent = 1;
    }

    write_indent(out, base_indent);
    out << "<" << model.container.tag_name;
    if (!model.container.static_classes.empty()) {
        out << " class=\"";
        for (size_t i = 0; i < model.container.static_classes.size(); ++i) {
            if (i > 0) out << " ";
            out << escape_html(model.container.static_classes[i]);
        }
        out << "\"";
    }
    for (const auto &[k, v] : model.container.static_attrs) {
        out << " " << k << "=\"" << escape_html(v) << "\"";
    }
    out << ">\n";

    write_indent(out, base_indent + 1);
    if (is_jinja2) {
        out << "{% for item in records %}\n";
    } else {
        out << "{{#records}}\n";
    }

    emit_schema_node(out, model, model, model.record_schema, nullptr, "item", is_jinja2, base_indent + 2);

    write_indent(out, base_indent + 1);
    if (is_jinja2) {
        out << "{% endfor %}\n";
    } else {
        out << "{{/records}}\n";
    }

    write_indent(out, base_indent);
    out << "</" << model.container.tag_name << ">\n";

    if (wrap_table) {
        out << "</table>\n";
    }

    return out.str();
}

} // namespace eidos
