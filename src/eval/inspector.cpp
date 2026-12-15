#include "eval/inspector.hpp"

#include "common/html_overlay.hpp"
#include "eval/anchor_locator.hpp"
#include "eval/record_extractor.hpp"
#include "fingerprint.hpp"

#include <jsoncons/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace eidos::eval {
namespace {

using common::append_html_escaped;
using common::begin_overlay_html;
using common::end_overlay_html;

void render_json_slot_value(std::string &out, const jsoncons::json &val) {
    if (val.is_string()) {
        append_html_escaped(out, val.as<std::string_view>());
    } else {
        std::string s;
        val.dump(s);
        append_html_escaped(out, s);
    }
}

void render_records_overlay(
    std::string &out,
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner,
    const ContainerLocateResult &loc) {
    EvalWorkspace ws;
    (void)extract_records_core(model, dom, interner, loc, ws);
    ws.json_out.push_back('}');

    jsoncons::json parsed;
    try {
        parsed = jsoncons::json::parse(ws.json_out);
    } catch (...) {
        out.append("<div class=\"eidos-container\"><em>Failed to parse extracted records</em></div>");
        return;
    }

    // Collect SimHash distances for child records if available
    std::vector<uint8_t> hamming_dists;
    if (loc.container_idx != EIDOS_NO_NODE &&
        loc.container_idx < dom.nodes.size() &&
        model.baseline.has_baseline) {
        for (uint32_t ch = dom.nodes[loc.container_idx].first_child_idx;
             ch != EIDOS_NO_NODE;
             ch = dom.nodes[ch].next_sibling_idx) {
            if (dom.nodes[ch].kind == FlatNodeKind::ELEMENT) {
                hamming_dists.push_back(
                    hamming_distance(dom.nodes[ch].simhash, model.baseline.centroid_simhash));
            }
        }
    }

    out.append("<div class=\"eidos-container\" data-anchor=\"");
    out.append(loc.matched_via_anchor ? "anchor" : "fallback");
    out.append("\"><div style=\"margin-bottom:8px;font-size:13px;\">"
               "<span class=\"eidos-badge\" style=\"background:#0284c7;\">Container: &lt;");
    append_html_escaped(out, model.container.tag_name);
    out.append("&gt;</span> <span class=\"eidos-badge\" style=\"background:#334155;\">");
    out.append(loc.matched_via_anchor ? "matched via anchor" : "cluster fallback");
    out.append("</span></div>");

    if (parsed.contains("records") && parsed["records"].is_array()) {
        size_t idx = 0;
        for (const auto &rec : parsed["records"].array_range()) {
            const uint8_t dist = (idx < hamming_dists.size()) ? hamming_dists[idx] : 0;
            const bool is_outlier = model.baseline.has_baseline && dist > model.simhash_max_hamming;

            out.append("<div class=\"eidos-record");
            if (is_outlier) out.append(" eidos-outlier");
            out.append("\"><div style=\"margin-bottom:4px;font-size:12px;color:#94a3b8;\">Record #");
            out.append(std::to_string(idx));
            if (model.baseline.has_baseline) {
                out.append(" &middot; SimHash Hamming: ");
                out.append(std::to_string(dist));
                if (is_outlier) {
                    out.append(" <span class=\"eidos-badge\" style=\"background:#dc2626;color:#fff;\">OUTLIER</span>");
                }
            }
            out.append("</div>");
            if (rec.is_object()) {
                for (const auto &kv : rec.object_range()) {
                    out.append("<span class=\"eidos-slot\"><span class=\"eidos-slot-name\">");
                    append_html_escaped(out, kv.key());
                    out.append(":</span>");
                    render_json_slot_value(out, kv.value());
                    out.append("</span>");
                }
            }
            out.append("</div>");
            ++idx;
        }
    }
    out.append("</div>");
}

} // namespace

std::string inspect_dom_html(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner) {
    std::string out;
    out.reserve(4096);
    begin_overlay_html(
        out,
        "Eidos Inspect Overlay",
        "<span class=\"eidos-badge\" style=\"background:#0284c7;\">Container</span>"
        "<span class=\"eidos-badge\" style=\"background:#16a34a;\">Record</span>"
        "<span class=\"eidos-badge\" style=\"background:#dc2626;\">SimHash Outlier</span>"
        "<span class=\"eidos-badge\" style=\"background:#7c3aed;\">Slot</span>");

    const PrimaryLocateResult primary = locate_primary_or_cluster(model, dom, interner);
    if (primary.active_model != nullptr && primary.loc.container_idx != EIDOS_NO_NODE) {
        render_records_overlay(out, *primary.active_model, dom, interner, primary.loc);
    } else {
        out.append("<div class=\"eidos-container\"><em>No matching container located.</em></div>");
    }

    end_overlay_html(out);
    return out;
}

} // namespace eidos::eval
