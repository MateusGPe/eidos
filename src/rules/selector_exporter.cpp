#include "rules/selector_exporter.hpp"
#include "common/json_escape.hpp"

#include <algorithm>
#include <charconv>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eidos::rules {
namespace {

using common::append_json_escaped;

struct PartitionedClasses {
    std::vector<std::string> raw;
    std::vector<std::string> css_groups;
};

struct SlotSelectorEntry {
    std::string name;
    std::string_view type;
    std::string target;
    bool required = false;
    float coverage = 0.0f;
    bool repeating = false;
    bool optional = false;
    PartitionedClasses classes;
    std::string selector;
    std::string absolute_selector;
    std::vector<std::string> alternatives;
    std::string xpath;
};

struct ContainerSelectorEntry {
    std::string tag;
    PartitionedClasses classes;
    std::string selector;
    std::vector<std::string> alternatives;
    std::string xpath;
};

struct RecordSelectorEntry {
    std::string tag;
    PartitionedClasses classes;
    std::string selector;
    std::string relative_selector;
    std::vector<std::string> alternatives;
    std::string xpath;
};

struct RegionSelectorReport {
    std::string region;
    ContainerSelectorEntry container;
    RecordSelectorEntry record;
    std::vector<SlotSelectorEntry> slots;
    std::vector<RegionSelectorReport> regions;
};

bool is_css_ident_char(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}

bool is_ascii_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

/// Escapes a CSS identifier (class name, id) deterministically per CSSOM rules.
std::string css_escape_ident(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (i == 0 && is_ascii_digit(c)) {
            out.append("\\3");
            out.push_back(static_cast<char>(c));
            out.push_back(' ');
        } else if (i == 0 && c == '-' && s.size() == 1) {
            out.append("\\-");
        } else if (i == 1 && s[0] == '-' && is_ascii_digit(c)) {
            out.append("\\3");
            out.push_back(static_cast<char>(c));
            out.push_back(' ');
        } else if (is_css_ident_char(c) || c >= 0x80) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('\\');
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

std::string css_escape_attr_value(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    for (char c : s) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

std::string xpath_string_literal(std::string_view s) {
    if (s.find('\'') == std::string_view::npos) {
        std::string out;
        out.reserve(s.size() + 2);
        out.push_back('\'');
        out.append(s);
        out.push_back('\'');
        return out;
    }
    if (s.find('"') == std::string_view::npos) {
        std::string out;
        out.reserve(s.size() + 2);
        out.push_back('"');
        out.append(s);
        out.push_back('"');
        return out;
    }
    std::string out = "concat(";
    bool first = true;
    size_t pos = 0;
    while (pos < s.size()) {
        const size_t q = s.find('\'', pos);
        if (q == std::string_view::npos) {
            if (!first) out.push_back(',');
            out.push_back('\'');
            out.append(s.substr(pos));
            out.push_back('\'');
            break;
        }
        if (q > pos) {
            if (!first) out.push_back(',');
            out.push_back('\'');
            out.append(s.substr(pos, q - pos));
            out.push_back('\'');
            first = false;
        }
        if (!first) out.push_back(',');
        out.append("\"'\"");
        first = false;
        pos = q + 1;
    }
    out.push_back(')');
    return out;
}

std::string_view slot_type_name(SlotType t) noexcept {
    switch (t) {
        case SlotType::TEXT:       return "TEXT";
        case SlotType::NUMBER:     return "NUMBER";
        case SlotType::CURRENCY:   return "CURRENCY";
        case SlotType::URL:        return "URL";
        case SlotType::ISO_DATE:   return "ISO_DATE";
        case SlotType::CLASS_LIST: return "CLASS_LIST";
        case SlotType::PHONE:      return "PHONE";
        case SlotType::EMAIL:      return "EMAIL";
        case SlotType::QUANTITY:   return "QUANTITY";
        case SlotType::DURATION:   return "DURATION";
        case SlotType::BOOLEAN:    return "BOOLEAN";
        case SlotType::PERCENTAGE: return "PERCENTAGE";
        case SlotType::IP_ADDRESS: return "IP_ADDRESS";
        case SlotType::UUID:       return "UUID";
        case SlotType::GEO_COORDS: return "GEO_COORDS";
    }
    return "TEXT";
}

PartitionedClasses partition_classes(const std::vector<std::string> &classes) {
    PartitionedClasses out;
    for (const auto &cls : classes) {
        if (cls.starts_with("eidos-css:")) {
            out.css_groups.push_back(cls);
        } else if (!cls.empty()) {
            out.raw.push_back(cls);
        }
    }
    return out;
}

std::string build_css_selector(
    std::string_view tag,
    const std::vector<std::string> &raw_classes) {
    std::string sel(tag);
    for (const auto &cls : raw_classes) {
        sel.push_back('.');
        sel.append(css_escape_ident(cls));
    }
    return sel;
}

std::string build_xpath_for_element(
    std::string_view axis,
    std::string_view tag,
    std::string_view id,
    const std::vector<std::string> &raw_classes,
    int nth_of_type = -1) {
    std::string xp(axis);
    xp.append(tag.empty() ? "*" : tag);
    std::vector<std::string> preds;
    if (!id.empty()) {
        preds.push_back("@id=" + xpath_string_literal(id));
    }
    for (const auto &cls : raw_classes) {
        preds.push_back("contains(concat(' ', normalize-space(@class), ' '), " +
                        xpath_string_literal(" " + cls + " ") + ")");
    }
    if (!preds.empty()) {
        xp.push_back('[');
        for (size_t i = 0; i < preds.size(); ++i) {
            if (i > 0) xp.append(" and ");
            xp.append(preds[i]);
        }
        xp.push_back(']');
    }
    if (nth_of_type > 0 && raw_classes.empty()) {
        xp.push_back('[');
        xp.append(std::to_string(nth_of_type));
        xp.push_back(']');
    }
    return xp;
}

std::string build_landmark_xpath(const LandmarkAnchor &lm) {
    if (!lm.valid || lm.text.empty()) return {};
    const std::string_view tag = lm.tag_name.empty() ? std::string_view("*") : std::string_view(lm.tag_name);
    std::string xp = "//";
    xp.append(tag);
    xp.append("[contains(normalize-space(.), ");
    xp.append(xpath_string_literal(lm.text));
    xp.append(")]");
    for (uint32_t up = 0; up < lm.lca_up_steps; ++up) {
        xp.append("/parent::*");
    }
    for (const auto &dt : lm.down_tags) {
        xp.push_back('/');
        xp.append(dt.empty() ? "*" : dt);
    }
    return xp;
}

std::string build_robust_locator_css(const RobustLocatorCandidate &rl) {
    std::string sel = rl.tag_name.empty() ? std::string("*") : rl.tag_name;
    if (!rl.required_id.empty()) {
        sel.push_back('#');
        sel.append(css_escape_ident(rl.required_id));
    }
    for (const auto &cls : rl.required_classes) {
        if (cls.starts_with("eidos-css:") || cls.empty()) continue;
        sel.push_back('.');
        sel.append(css_escape_ident(cls));
    }
    for (const auto &[attr, val] : rl.stable_attrs) {
        sel.push_back('[');
        sel.append(attr);
        sel.append("=\"");
        sel.append(css_escape_attr_value(val));
        sel.append("\"]");
    }
    if (rl.nth_of_type > 0) {
        sel.append(":nth-of-type(");
        sel.append(std::to_string(rl.nth_of_type));
        sel.push_back(')');
    }
    return sel;
}

std::string build_anchor_path_css(const std::vector<AnchorStep> &path) {
    std::string sel;
    for (const auto &step : path) {
        if (!sel.empty()) sel.append(" > ");
        sel.append(step.tag_name.empty() ? "*" : step.tag_name);
        if (!step.required_id.empty()) {
            sel.push_back('#');
            sel.append(css_escape_ident(step.required_id));
        }
        bool has_raw_class = false;
        for (const auto &cls : step.required_classes) {
            if (cls.starts_with("eidos-css:") || cls.empty()) continue;
            sel.push_back('.');
            sel.append(css_escape_ident(cls));
            has_raw_class = true;
        }
        if (!has_raw_class && step.sibling_index_fallback >= 0) {
            sel.append(":nth-of-type(");
            sel.append(std::to_string(step.sibling_index_fallback + 1));
            sel.push_back(')');
        }
    }
    return sel;
}

void push_unique_alt(
    std::vector<std::string> &alts,
    std::string_view primary,
    std::string candidate) {
    if (candidate.empty() || candidate == primary) return;
    if (std::find(alts.begin(), alts.end(), candidate) == alts.end()) {
        alts.push_back(std::move(candidate));
    }
}

std::string join_selectors(std::string_view prefix, std::string_view rel) {
    if (prefix.empty()) return std::string(rel);
    if (rel.empty()) return std::string(prefix);
    std::string out;
    out.reserve(prefix.size() + 3 + rel.size());
    out.append(prefix);
    out.append(" > ");
    out.append(rel);
    return out;
}

std::string join_xpath(std::string_view prefix, std::string_view rel) {
    if (prefix.empty()) return std::string(rel);
    if (rel.empty()) return std::string(prefix);
    std::string out;
    out.reserve(prefix.size() + rel.size() + 2);
    out.append(prefix);
    if (!rel.starts_with("/")) out.push_back('/');
    out.append(rel);
    return out;
}

void append_slot_entry(
    const CompiledModel &model,
    const SchemaNode &node,
    const PartitionedClasses &classes,
    int32_t slot_id,
    std::string target,
    const std::string &rel_sel,
    const std::string &rel_xpath,
    const RecordSelectorEntry &rec,
    bool include_xpath,
    std::vector<SlotSelectorEntry> &out) {
    if (slot_id < 0 || static_cast<size_t>(slot_id) >= model.slots.size()) return;
    const SlotMetrics &sm = model.slots[static_cast<size_t>(slot_id)];

    SlotSelectorEntry entry;
    entry.name = sm.name;
    entry.type = slot_type_name(sm.inferred_type);
    entry.target = std::move(target);
    entry.required = sm.required;
    entry.coverage = sm.coverage;
    entry.repeating = node.is_repeating;
    entry.optional = node.is_optional;
    entry.classes = classes;
    entry.selector = rel_sel;
    entry.absolute_selector = join_selectors(rec.selector, rel_sel);

    for (const auto &[attr, val] : node.static_attrs) {
        if (attr == "id" && !val.empty()) {
            push_unique_alt(entry.alternatives, entry.selector,
                            node.tag_name + "#" + css_escape_ident(val));
        } else if (!attr.empty() && !val.empty()) {
            push_unique_alt(entry.alternatives, entry.selector,
                            node.tag_name + "[" + attr + "=\"" + css_escape_attr_value(val) + "\"]");
        }
    }

    if (include_xpath) {
        entry.xpath = rel_xpath.empty() ? std::string(".") : rel_xpath;
    }

    out.push_back(std::move(entry));
}

void collect_slot_entries(
    const CompiledModel &model,
    const SchemaNode &node,
    const RecordSelectorEntry &rec,
    const std::string &rel_sel,
    const std::string &rel_xpath,
    int sibling_nth,
    bool needs_nth,
    bool include_xpath,
    std::vector<SlotSelectorEntry> &out) {
    if (node.is_virtual_record) {
        std::map<std::string, int> tag_totals;
        for (const auto &ch : node.children) tag_totals[ch.tag_name] += 1;
        std::map<std::string, int> tag_seen;
        for (const auto &ch : node.children) {
            const int nth = ++tag_seen[ch.tag_name];
            const auto ch_cls = partition_classes(ch.static_classes);
            const bool ambig = (tag_totals[ch.tag_name] > 1) && ch_cls.raw.empty() && !ch.is_repeating;
            const std::string ch_sel = build_css_selector(ch.tag_name, ch_cls.raw);
            const std::string ch_xp = build_xpath_for_element(
                "", ch.tag_name, "", ch_cls.raw, ambig ? nth : -1);
            collect_slot_entries(model, ch, rec, ch_sel, ch_xp, nth, ambig, include_xpath, out);
        }
        return;
    }

    const auto classes = partition_classes(node.static_classes);
    std::string my_sel = rel_sel;
    if (!my_sel.empty() && needs_nth && classes.raw.empty()) {
        my_sel += ":nth-of-type(" + std::to_string(sibling_nth) + ")";
    }

    if (node.class_slot_id >= 0) {
        append_slot_entry(model, node, classes, node.class_slot_id, "classes",
                          my_sel, rel_xpath, rec, include_xpath, out);
    }
    if (node.text_slot_id >= 0) {
        append_slot_entry(model, node, classes, node.text_slot_id, "text",
                          my_sel, rel_xpath, rec, include_xpath, out);
    }
    for (const auto &[attr, sid] : node.dynamic_attrs) {
        append_slot_entry(model, node, classes, sid, "attr:" + attr,
                          my_sel, rel_xpath, rec, include_xpath, out);
    }

    std::map<std::string, int> tag_totals;
    for (const auto &ch : node.children) tag_totals[ch.tag_name] += 1;
    std::map<std::string, int> tag_seen;
    for (const auto &ch : node.children) {
        const int nth = ++tag_seen[ch.tag_name];
        const auto ch_cls = partition_classes(ch.static_classes);
        const bool ambig = (tag_totals[ch.tag_name] > 1) && ch_cls.raw.empty() && !ch.is_repeating;
        const std::string ch_css = build_css_selector(ch.tag_name, ch_cls.raw);
        const std::string next_sel = join_selectors(my_sel, ch_css);
        const std::string ch_xp = build_xpath_for_element(
            "", ch.tag_name, "", ch_cls.raw, ambig ? nth : -1);
        const std::string next_xp = join_xpath(rel_xpath, ch_xp);
        collect_slot_entries(model, ch, rec, next_sel, next_xp, nth, ambig, include_xpath, out);
    }
}

RegionSelectorReport build_region_report(
    const CompiledModel &model,
    const SelectorExportOptions &opts) {
    RegionSelectorReport rep;
    rep.region = model.region_name.empty() ? std::string("primary") : model.region_name;

    // Container
    rep.container.tag = model.container.tag_name;
    rep.container.classes = partition_classes(model.container.static_classes);
    rep.container.selector = build_css_selector(model.container.tag_name, rep.container.classes.raw);

    std::vector<RobustLocatorCandidate> sorted_locators = model.container.robust_locators;
    std::stable_sort(sorted_locators.begin(), sorted_locators.end(),
                     [](const RobustLocatorCandidate &a, const RobustLocatorCandidate &b) {
                         return a.specificity_score > b.specificity_score;
                     });
    for (const auto &rl : sorted_locators) {
        push_unique_alt(rep.container.alternatives, rep.container.selector, build_robust_locator_css(rl));
    }
    if (!model.container.anchor_path.empty()) {
        push_unique_alt(rep.container.alternatives, rep.container.selector,
                        build_anchor_path_css(model.container.anchor_path));
    }

    const std::string lm_xpath = build_landmark_xpath(model.container.landmark);
    if (!lm_xpath.empty()) {
        rep.container.xpath = lm_xpath;
    } else if (opts.include_xpath && !rep.container.tag.empty()) {
        rep.container.xpath = build_xpath_for_element("//", rep.container.tag, "", rep.container.classes.raw);
    }

    // Record
    rep.record.tag = model.record_schema.tag_name;
    rep.record.classes = partition_classes(model.record_schema.static_classes);
    const std::string rec_sel = build_css_selector(model.record_schema.tag_name, rep.record.classes.raw);
    if (model.is_doc_root_fallback || model.record_schema.is_virtual_record) {
        rep.record.selector = rep.container.selector;
        rep.record.relative_selector = "";
    } else if (rep.container.tag == "body" || rep.container.tag == "html" || rep.container.selector.empty()) {
        rep.record.selector = rec_sel;
        rep.record.relative_selector = rec_sel;
    } else {
        rep.record.selector = join_selectors(rep.container.selector, rec_sel);
        rep.record.relative_selector = rec_sel;
    }
    if (!lm_xpath.empty() && !rep.record.relative_selector.empty()) {
        rep.record.xpath = lm_xpath + "/" + build_xpath_for_element("", rep.record.tag, "", rep.record.classes.raw);
    } else if (opts.include_xpath) {
        if (!rep.container.xpath.empty() && !rep.record.relative_selector.empty()) {
            rep.record.xpath = rep.container.xpath + "/" +
                               build_xpath_for_element("", rep.record.tag, "", rep.record.classes.raw);
        } else if (!rep.record.tag.empty()) {
            rep.record.xpath = build_xpath_for_element("//", rep.record.tag, "", rep.record.classes.raw);
        }
    }

    // Slots
    collect_slot_entries(model, model.record_schema, rep.record, "", "", 1, false, opts.include_xpath, rep.slots);

    // Nested regions
    rep.regions.reserve(model.regions.size());
    for (const auto &sub : model.regions) {
        rep.regions.push_back(build_region_report(sub, opts));
    }

    return rep;
}

void append_float_json(std::string &out, float v) {
    char buf[64];
    auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
    if (ec == std::errc()) {
        out.append(buf, static_cast<size_t>(ptr - buf));
    } else {
        out.append("0");
    }
}

void append_string_array_json(std::string &out, const std::vector<std::string> &items) {
    out.push_back('[');
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out.push_back(',');
        append_json_escaped(out, items[i]);
    }
    out.push_back(']');
}

void append_region_json(std::string &out, const RegionSelectorReport &rep) {
    out.append("{\"region\":");
    append_json_escaped(out, rep.region);

    out.append(",\"container\":{\"tag\":");
    append_json_escaped(out, rep.container.tag);
    out.append(",\"classes\":");
    append_string_array_json(out, rep.container.classes.raw);
    out.append(",\"css_groups\":");
    append_string_array_json(out, rep.container.classes.css_groups);
    out.append(",\"selector\":");
    append_json_escaped(out, rep.container.selector);
    out.append(",\"alternatives\":");
    append_string_array_json(out, rep.container.alternatives);
    if (!rep.container.xpath.empty()) {
        out.append(",\"xpath\":");
        append_json_escaped(out, rep.container.xpath);
    }
    out.push_back('}');

    out.append(",\"record\":{\"tag\":");
    append_json_escaped(out, rep.record.tag);
    out.append(",\"classes\":");
    append_string_array_json(out, rep.record.classes.raw);
    out.append(",\"css_groups\":");
    append_string_array_json(out, rep.record.classes.css_groups);
    out.append(",\"selector\":");
    append_json_escaped(out, rep.record.selector);
    out.append(",\"relative_selector\":");
    append_json_escaped(out, rep.record.relative_selector);
    out.append(",\"alternatives\":");
    append_string_array_json(out, rep.record.alternatives);
    if (!rep.record.xpath.empty()) {
        out.append(",\"xpath\":");
        append_json_escaped(out, rep.record.xpath);
    }
    out.push_back('}');

    out.append(",\"slots\":[");
    for (size_t i = 0; i < rep.slots.size(); ++i) {
        if (i > 0) out.push_back(',');
        const auto &s = rep.slots[i];
        out.append("{\"name\":");
        append_json_escaped(out, s.name);
        out.append(",\"type\":");
        append_json_escaped(out, s.type);
        out.append(",\"target\":");
        append_json_escaped(out, s.target);
        out.append(",\"required\":");
        out.append(s.required ? "true" : "false");
        out.append(",\"coverage\":");
        append_float_json(out, s.coverage);
        out.append(",\"repeating\":");
        out.append(s.repeating ? "true" : "false");
        out.append(",\"optional\":");
        out.append(s.optional ? "true" : "false");
        out.append(",\"classes\":");
        append_string_array_json(out, s.classes.raw);
        out.append(",\"css_groups\":");
        append_string_array_json(out, s.classes.css_groups);
        out.append(",\"selector\":");
        append_json_escaped(out, s.selector);
        out.append(",\"absolute_selector\":");
        append_json_escaped(out, s.absolute_selector);
        out.append(",\"alternatives\":");
        append_string_array_json(out, s.alternatives);
        if (!s.xpath.empty()) {
            out.append(",\"xpath\":");
            append_json_escaped(out, s.xpath);
        }
        out.push_back('}');
    }
    out.push_back(']');

    if (!rep.regions.empty()) {
        out.append(",\"regions\":[");
        for (size_t i = 0; i < rep.regions.size(); ++i) {
            if (i > 0) out.push_back(',');
            append_region_json(out, rep.regions[i]);
        }
        out.push_back(']');
    }

    out.push_back('}');
}

void append_class_list_text(std::string &out, const PartitionedClasses &cls) {
    if (!cls.raw.empty()) {
        out.append("  classes=[");
        for (size_t i = 0; i < cls.raw.size(); ++i) {
            if (i > 0) out.append(", ");
            out.append(cls.raw[i]);
        }
        out.push_back(']');
    }
    if (!cls.css_groups.empty()) {
        out.append("  css_groups=[");
        for (size_t i = 0; i < cls.css_groups.size(); ++i) {
            if (i > 0) out.append(", ");
            out.append(cls.css_groups[i]);
        }
        out.push_back(']');
    }
}

void append_region_text(std::string &out, const RegionSelectorReport &rep) {
    out.append("region: ");
    out.append(rep.region);
    out.push_back('\n');

    out.append("container: ");
    out.append(rep.container.selector);
    append_class_list_text(out, rep.container.classes);
    out.push_back('\n');
    for (const auto &alt : rep.container.alternatives) {
        out.append("  alt: ");
        out.append(alt);
        out.push_back('\n');
    }
    if (!rep.container.xpath.empty()) {
        out.append("  xpath: ");
        out.append(rep.container.xpath);
        out.push_back('\n');
    }

    out.append("record: ");
    out.append(rep.record.selector);
    append_class_list_text(out, rep.record.classes);
    out.push_back('\n');
    if (!rep.record.xpath.empty()) {
        out.append("  xpath: ");
        out.append(rep.record.xpath);
        out.push_back('\n');
    }

    out.append("slots:\n");
    for (const auto &s : rep.slots) {
        out.append("  - ");
        out.append(s.name);
        out.append(" (");
        out.append(s.type);
        out.append(s.required ? ", required, " : ", optional, ");
        out.append(s.target);
        out.append("): ");
        out.append(s.selector.empty() ? ":scope" : s.selector);
        append_class_list_text(out, s.classes);
        out.push_back('\n');
        for (const auto &alt : s.alternatives) {
            out.append("      alt: ");
            out.append(alt);
            out.push_back('\n');
        }
        if (!s.xpath.empty()) {
            out.append("      xpath: ");
            out.append(s.xpath);
            out.push_back('\n');
        }
    }

    for (const auto &sub : rep.regions) {
        out.push_back('\n');
        append_region_text(out, sub);
    }
}

} // namespace

std::string export_model_selectors(
    const CompiledModel &model,
    const SelectorExportOptions &opts) {
    const RegionSelectorReport rep = build_region_report(model, opts);
    std::string out;
    out.reserve(1024);
    if (opts.format == SelectorExportFormat::TEXT) {
        append_region_text(out, rep);
    } else {
        append_region_json(out, rep);
    }
    return out;
}

} // namespace eidos::rules
