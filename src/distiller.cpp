#include "distiller.hpp"
#include "common/hex_utils.hpp"
#include "common/html_overlay.hpp"
#include "fingerprint.hpp"
#include "mdr_cluster.hpp"

#include <jsoncons/json.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <vector>

namespace eidos {
namespace {

bool is_void_tag(std::string_view tag) noexcept {
    constexpr std::array<std::string_view, 14> kVoid{
        "area", "base", "br", "col", "embed", "hr", "img",
        "input", "link", "meta", "param", "source", "track", "wbr"
    };
    for (std::string_view v : kVoid) {
        if (tag == v) return true;
    }
    return false;
}

bool is_pruned_subtree_tag(std::string_view tag) noexcept {
    return tag == "svg" || tag == "head" || tag == "meta" ||
           tag == "link" || tag == "iframe" || tag == "path" ||
           tag == "script" || tag == "style" || tag == "noscript" ||
           tag == "template";
}

bool is_kept_attr(std::string_view name, std::string_view val) noexcept {
    if (name == "id" || name == "href" || name == "src" || name == "alt" ||
        name == "title" || name == "datetime" || name == "name" ||
        name == "role" || name == "aria-label" || name == "itemprop") {
        return !val.empty();
    }
    return name.starts_with("data-") && !val.empty() && val.size() <= 64;
}

void append_html_escaped(std::string &out, std::string_view s) {
    for (char c : s) {
        switch (c) {
            case '&': out.append("&amp;"); break;
            case '<': out.append("&lt;"); break;
            case '>': out.append("&gt;"); break;
            case '"': out.append("&quot;"); break;
            default: out.push_back(c); break;
        }
    }
}

std::vector<std::string> collect_clean_classes(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed) {
    std::vector<std::string> out;
    const FlatNode &fn = dom.nodes[node_idx];
    for (uint16_t i = 0; i < fn.class_span_len; ++i) {
        const std::string_view tok = interner.resolve(dom.class_token_ids[fn.class_span_offset + i]);
        if (tok.empty()) continue;
        if (ignore_hashed && is_hashed_class(tok)) continue;
        out.emplace_back(tok);
    }
    return out;
}

void append_open_tag(
    std::string &out,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    const DistillConfig &cfg) {
    const FlatNode &fn = dom.nodes[node_idx];
    const std::string_view tag = interner.resolve(fn.tag_id);
    out.push_back('<');
    out.append(tag);

    bool wrote_class = false;
    for (uint16_t i = 0; i < fn.class_span_len; ++i) {
        const std::string_view tok = interner.resolve(dom.class_token_ids[fn.class_span_offset + i]);
        if (tok.empty()) continue;
        if (cfg.ignore_hashed_classes && is_hashed_class(tok)) continue;
        if (!wrote_class) {
            out.append(" class=\"");
            wrote_class = true;
        } else {
            out.push_back(' ');
        }
        append_html_escaped(out, tok);
    }
    if (wrote_class) {
        out.push_back('"');
    }

    for (uint16_t i = 0; i < fn.attr_span_len; ++i) {
        const FlatAttr &fa = dom.attrs[fn.attr_span_offset + i];
        const std::string_view aname = interner.resolve(fa.name_id);
        const std::string_view aval = dom.attr_value_view(fa);
        if (is_kept_attr(aname, aval)) {
            out.push_back(' ');
            out.append(aname);
            out.append("=\"");
            append_html_escaped(out, aval);
            out.push_back('"');
        }
    }
    out.push_back('>');
}

void render_subtree_html(
    std::string &out,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    const DistillConfig &cfg,
    size_t byte_budget) {
    if (node_idx >= dom.nodes.size() || out.size() >= byte_budget) {
        return;
    }
    const FlatNode &fn = dom.nodes[node_idx];
    if (fn.kind == FlatNodeKind::TEXT) {
        std::string_view txt = dom.text_view(fn);
        if (txt.empty()) return;
        const bool truncated = (cfg.max_text_chars > 0 && txt.size() > cfg.max_text_chars);
        if (truncated) {
            txt = txt.substr(0, cfg.max_text_chars);
        }
        append_html_escaped(out, txt);
        if (truncated) {
            out.append("...");
        }
        return;
    }

    const std::string_view tag = interner.resolve(fn.tag_id);
    if (tag.empty() || is_pruned_subtree_tag(tag)) {
        return;
    }

    append_open_tag(out, dom, node_idx, interner, cfg);
    if (is_void_tag(tag)) {
        return;
    }

    for (uint32_t c = fn.first_child_idx; c != EIDOS_NO_NODE; c = dom.nodes[c].next_sibling_idx) {
        if (out.size() >= byte_budget) break;
        render_subtree_html(out, dom, c, interner, cfg, byte_budget);
    }

    if (out.size() + tag.size() + 3 <= byte_budget) {
        out.append("</");
        out.append(tag);
        out.push_back('>');
    }
}

std::string render_candidate_html(
    const FlatDom &dom,
    const ContainerCandidate &cand,
    const StringInterner &interner,
    const DistillConfig &cfg,
    size_t byte_budget) {
    if (cand.container_node_per_doc.empty()) {
        return {};
    }
    const uint32_t c_idx = cand.container_node_per_doc[0];
    if (c_idx == EIDOS_NO_NODE || c_idx >= dom.nodes.size()) {
        return {};
    }

    std::string out;
    out.reserve(std::min<size_t>(byte_budget, 2048));
    append_open_tag(out, dom, c_idx, interner, cfg);

    const uint32_t limit = std::min<uint32_t>(
        cfg.max_instances_per_container,
        static_cast<uint32_t>(cand.instances.size()));
    for (uint32_t i = 0; i < limit && out.size() < byte_budget; ++i) {
        for (uint32_t r_idx : cand.instances[i].root_node_indices) {
            if (out.size() >= byte_budget) break;
            render_subtree_html(out, dom, r_idx, interner, cfg, byte_budget);
        }
    }

    if (cand.instances.size() > limit) {
        const size_t omitted = cand.instances.size() - limit;
        const std::string comment = "<!-- ... " + std::to_string(omitted) + " more similar items ... -->";
        if (out.size() + comment.size() <= byte_budget) {
            out.append(comment);
        }
    }

    const std::string_view ctag = interner.resolve(dom.nodes[c_idx].tag_id);
    if (out.size() + ctag.size() + 3 <= byte_budget) {
        out.append("</");
        out.append(ctag);
        out.push_back('>');
    }
    return out;
}

uint32_t find_detail_root(const FlatDom &dom, const StringInterner &interner) noexcept {
    for (std::string_view preferred : {"main", "article", "body"}) {
        const uint32_t tid = interner.find(preferred);
        if (tid != 0) {
            for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
                if (dom.nodes[i].kind == FlatNodeKind::ELEMENT && dom.nodes[i].tag_id == tid) {
                    return i;
                }
            }
        }
    }
    return dom.nodes.empty() ? EIDOS_NO_NODE : 0;
}

} // namespace

std::string distill_dom(
    FlatDom &dom,
    const StringInterner &interner,
    const DistillConfig &cfg) {
    if (dom.nodes.empty()) {
        return (cfg.format == DistillFormat::JSON)
            ? R"({"mode":"empty","raw_node_count":0,"candidates":[]})"
            : std::string{};
    }

    compute_merkle_hashes(dom);
    compute_simhashes(dom, interner, cfg.ignore_hashed_classes);

    MdrConfig mdr_cfg;
    mdr_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;

    const size_t max_k = std::max<uint32_t>(1, cfg.top_k_containers);

    std::vector<FlatDom> doms;
    doms.push_back(std::move(dom));
    const auto cands = discover_top_candidates(doms, interner, mdr_cfg, max_k);
    dom = std::move(doms[0]);

    const size_t cap = (cfg.max_output_bytes > 0) ? cfg.max_output_bytes : 16384;

    if (cfg.format == DistillFormat::JSON) {
        jsoncons::json root(jsoncons::json_object_arg);
        root["raw_node_count"] = dom.nodes.size();
        jsoncons::json arr(jsoncons::json_array_arg);

        if (!cands.empty()) {
            root["mode"] = "candidates";
            for (size_t i = 0; i < cands.size(); ++i) {
                const auto &c = cands[i];
                const uint32_t c_idx = c.container_node_per_doc.empty()
                    ? EIDOS_NO_NODE
                    : c.container_node_per_doc[0];
                if (c_idx == EIDOS_NO_NODE || c_idx >= dom.nodes.size()) continue;

                jsoncons::json item(jsoncons::json_object_arg);
                item["rank"] = i;
                item["tag"] = std::string(interner.resolve(dom.nodes[c_idx].tag_id));
                item["classes"] = collect_clean_classes(dom, c_idx, interner, cfg.ignore_hashed_classes);
                item["stride"] = c.stride;
                item["instance_count"] = c.instances.size();
                item["simhash"] = common::u64_to_hex(dom.nodes[c_idx].simhash);
                item["html"] = render_candidate_html(dom, c, interner, cfg, cap);
                arr.push_back(std::move(item));
            }
        } else {
            root["mode"] = "detail";
            const uint32_t droot = find_detail_root(dom, interner);
            if (droot != EIDOS_NO_NODE) {
                std::string snippet;
                render_subtree_html(snippet, dom, droot, interner, cfg, cap);
                jsoncons::json item(jsoncons::json_object_arg);
                item["rank"] = 0;
                item["tag"] = std::string(interner.resolve(dom.nodes[droot].tag_id));
                item["classes"] = collect_clean_classes(dom, droot, interner, cfg.ignore_hashed_classes);
                item["stride"] = 1;
                item["instance_count"] = 1;
                item["simhash"] = common::u64_to_hex(dom.nodes[droot].simhash);
                item["html"] = std::move(snippet);
                arr.push_back(std::move(item));
            }
        }
        root["candidates"] = std::move(arr);
        std::string out;
        root.dump(out);
        return out;
    }

    if (cfg.format == DistillFormat::OVERLAY_HTML) {
#if !EIDOS_HAS_INSPECT_OVERLAY
        return {};
#else
        std::string out;
        out.reserve(4096);
        common::begin_overlay_html(
            out,
            "Eidos MDR Distill Overlay",
            "<span class=\"eidos-badge\" style=\"background:#d97706;\">MDR Candidate Region</span>"
            "<span class=\"eidos-badge\" style=\"background:#059669;\">Sampled Record</span>");
        if (cands.empty()) {
            out.append("<div class=\"eidos-mdr-candidate\"><em>No repeating MDR candidate containers detected.</em></div>");
        } else {
            for (size_t i = 0; i < cands.size(); ++i) {
                const auto &c = cands[i];
                out.append("<div class=\"eidos-mdr-candidate\"><div style=\"margin-bottom:6px;font-size:12px;\">"
                           "<span class=\"eidos-badge\" style=\"background:#d97706;\">Candidate #");
                out.append(std::to_string(i));
                out.append("</span> instances: ");
                out.append(std::to_string(c.instances.size()));
                out.append(" &middot; stride: ");
                out.append(std::to_string(c.stride));
                out.append("</div><div class=\"eidos-mdr-item\">");
                out.append(render_candidate_html(dom, c, interner, cfg, cap));
                out.append("</div></div>");
            }
        }
        common::end_overlay_html(out);
        return out;
#endif
    }

    if (cfg.format == DistillFormat::OVERLAY_HTML) {
#if !EIDOS_HAS_INSPECT_OVERLAY
        return {};
#else
        std::string out;
        out.reserve(4096);
        common::begin_overlay_html(
            out,
            "Eidos MDR Distill Overlay",
            "<span class=\"eidos-badge\" style=\"background:#d97706;\">MDR Candidate Region</span>"
            "<span class=\"eidos-badge\" style=\"background:#059669;\">Sampled Record</span>");
        if (cands.empty()) {
            out.append("<div class=\"eidos-mdr-candidate\"><em>No repeating MDR candidate containers detected.</em></div>");
        } else {
            for (size_t i = 0; i < cands.size(); ++i) {
                const auto &c = cands[i];
                out.append("<div class=\"eidos-mdr-candidate\"><div style=\"margin-bottom:6px;font-size:12px;\">"
                           "<span class=\"eidos-badge\" style=\"background:#d97706;\">Candidate #");
                out.append(std::to_string(i));
                out.append("</span> instances: ");
                out.append(std::to_string(c.instances.size()));
                out.append(" &middot; stride: ");
                out.append(std::to_string(c.stride));
                out.append("</div><div class=\"eidos-mdr-item\">");
                out.append(render_candidate_html(dom, c, interner, cfg, cap));
                out.append("</div></div>");
            }
        }
        common::end_overlay_html(out);
        return out;
#endif
    }

    std::string out;
    if (!cands.empty()) {
        for (size_t i = 0; i < cands.size() && out.size() < cap; ++i) {
            if (i > 0 && out.size() + 1 < cap) {
                out.push_back('\n');
            }
            out.append(render_candidate_html(dom, cands[i], interner, cfg, cap - out.size()));
        }
    } else {
        const uint32_t droot = find_detail_root(dom, interner);
        if (droot != EIDOS_NO_NODE) {
            render_subtree_html(out, dom, droot, interner, cfg, cap);
        }
    }
    if (out.size() > cap) {
        out.resize(cap);
    }
    return out;
}

} // namespace eidos
