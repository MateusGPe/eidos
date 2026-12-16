#include "api/fit_full_page.hpp"
#include "api/fit_orchestrator.hpp"
#include "common/html_tags.hpp"
#include "fingerprint.hpp"
#include "rule_compiler.hpp"

#include <algorithm>
#include <string_view>

namespace eidos::api {
namespace {

bool contains_ci(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty() || haystack.size() < needle.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            unsigned char b = static_cast<unsigned char>(needle[j]);
            if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + 32);
            if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b + 32);
            if (a != b) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

bool is_page_boilerplate_node(
    const eidos::FlatDom &dom,
    uint32_t u,
    const eidos::StringInterner &interner,
    bool preserve_page_chrome) noexcept {
    const eidos::FlatNode &n = dom.nodes[u];
    if (n.kind != eidos::FlatNodeKind::ELEMENT) {
        return false;
    }
    const std::string_view tag = interner.resolve(n.tag_id);
    if (eidos::common::is_ignored_tag(tag)) {
        return true;
    }
    if (!preserve_page_chrome && eidos::common::is_page_chrome_tag(tag)) {
        return true;
    }
    for (uint16_t i = 0; i < n.attr_span_len; ++i) {
        const eidos::FlatAttr &fa = dom.attrs[n.attr_span_offset + i];
        const std::string_view k = interner.resolve(fa.name_id);
        const std::string_view v = dom.attr_value_view(fa);
        if ((k == "aria-modal" && v == "true") ||
            (k == "role" && v == "dialog") ||
            k == "hidden" ||
            (k == "style" && (contains_ci(v, "display:none") || contains_ci(v, "display: none")))) {
            return true;
        }
    }
    for (uint16_t i = 0; i < n.class_span_len; ++i) {
        const std::string_view cls = interner.resolve(dom.class_token_ids[n.class_span_offset + i]);
        if (contains_ci(cls, "modal") || contains_ci(cls, "displaynone") ||
            contains_ci(cls, "toast") || contains_ci(cls, "snackbar")) {
            return true;
        }
    }
    return false;
}

bool schema_matches_container(
    const eidos::SchemaNode &node,
    const eidos::ContainerSpec &spec) noexcept {
    if (!node.region_ref.empty() || !node.children.empty() || node.tag_name != spec.tag_name) {
        return false;
    }
    for (const auto &req_cls : spec.static_classes) {
        bool found = false;
        for (const auto &nc : node.static_classes) {
            if (nc == req_cls) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    for (const auto &[ak, av] : spec.static_attrs) {
        if (ak != "id") {
            continue;
        }
        bool found_id = false;
        for (const auto &[nk, nv] : node.static_attrs) {
            if (nk == "id" && nv == av) {
                found_id = true;
                break;
            }
        }
        if (!found_id) {
            return false;
        }
    }
    return true;
}

bool bind_region_ref_recursive(
    eidos::SchemaNode &node,
    const eidos::CompiledModel &reg) {
    if (schema_matches_container(node, reg.container)) {
        node.region_ref = reg.region_name;
        return true;
    }
    for (auto &ch : node.children) {
        if (bind_region_ref_recursive(ch, reg)) {
            return true;
        }
    }
    return false;
}

} // namespace

std::string derive_region_name(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const eidos::ContainerCandidate &cand,
    size_t rank_idx) {
    if (cand.is_doc_root_fallback) {
        return "page";
    }
    for (size_t d = 0; d < cand.container_node_per_doc.size() && d < doms.size(); ++d) {
        const uint32_t c_idx = cand.container_node_per_doc[d];
        if (c_idx == eidos::EIDOS_NO_NODE || c_idx >= doms[d].nodes.size()) {
            continue;
        }
        const auto &dom = doms[d];
        const auto &fn = dom.nodes[c_idx];
        std::string name(interner.resolve(fn.tag_id));
        for (uint16_t i = 0; i < fn.attr_span_len; ++i) {
            const auto &fa = dom.attrs[fn.attr_span_offset + i];
            if (interner.resolve(fa.name_id) == "id") {
                const auto val = dom.attr_value_view(fa);
                if (!val.empty()) {
                    name.push_back('#');
                    name.append(val);
                    return name;
                }
            }
        }
        if (fn.class_span_len > 0) {
            name.push_back('.');
            name.append(interner.resolve(dom.class_token_ids[fn.class_span_offset]));
        }
        return name;
    }
    return "region_" + std::to_string(rank_idx);
}

std::vector<eidos::FlatDom> make_masked_doms(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const std::vector<eidos::ContainerCandidate> &mask_cands,
    bool preserve_page_chrome) {
    std::vector<eidos::FlatDom> masked = doms;
    for (auto &d : masked) {
        for (uint32_t u = 0; u < d.nodes.size(); ++u) {
            if (is_page_boilerplate_node(d, u, interner, preserve_page_chrome)) {
                d.nodes[u].first_child_idx = eidos::EIDOS_NO_NODE;
                d.nodes[u].attr_span_len = 0;
                d.nodes[u].class_span_len = 0;
                d.nodes[u].text_len = 0;
            }
        }
    }
    for (const auto &mc : mask_cands) {
        if (mc.is_doc_root_fallback) {
            continue;
        }
        for (size_t d = 0; d < mc.container_node_per_doc.size() && d < masked.size(); ++d) {
            const uint32_t c_idx = mc.container_node_per_doc[d];
            if (c_idx != eidos::EIDOS_NO_NODE && c_idx < masked[d].nodes.size()) {
                masked[d].nodes[c_idx].first_child_idx = eidos::EIDOS_NO_NODE;
            }
        }
    }
    return masked;
}

eidos_model_t *run_iterative_full_page_fit(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const eidos_config_t &cfg,
    const eidos::MdrConfig &mdr_cfg,
    const std::vector<std::string> &seeds,
    const std::vector<eidos::LabeledSeed> &labeled) {
    std::vector<eidos::FlatDom> working = make_masked_doms(doms, interner, {}, true);
    for (auto &dom : working) {
        eidos::compute_merkle_hashes(dom);
        eidos::compute_simhashes(dom, interner, cfg.ignore_hashed_classes);
    }

    eidos::MdrConfig list_cfg = mdr_cfg;
    list_cfg.fit_mode = eidos::FitMode::LIST;
    list_cfg.allow_nav_chrome_containers = true;

    const uint32_t max_iters = std::max<uint32_t>(cfg.top_k_regions, 8U);
    std::vector<eidos::CompiledModel> regions;
    std::vector<std::string> used_names;

    for (uint32_t iter = 0; iter < max_iters; ++iter) {
        const auto cand = eidos::discover_records(working, interner, list_cfg);
        if (!cand.has_value() || cand->instances.empty() || cand->is_doc_root_fallback) {
            break;
        }

        std::string reg_name = derive_region_name(doms, interner, *cand, iter);
        if (std::find(used_names.begin(), used_names.end(), reg_name) != used_names.end()) {
            reg_name += "_" + std::to_string(iter);
        }
        used_names.push_back(reg_name);

        auto reg = compile_candidate_model(
            doms, interner, cfg, *cand, seeds, labeled, std::move(reg_name));
        regions.push_back(std::move(*reg));

        bool masked_any = false;
        for (size_t d = 0; d < cand->container_node_per_doc.size() && d < working.size(); ++d) {
            const uint32_t c_idx = cand->container_node_per_doc[d];
            if (c_idx != eidos::EIDOS_NO_NODE && c_idx < working[d].nodes.size() &&
                working[d].nodes[c_idx].first_child_idx != eidos::EIDOS_NO_NODE) {
                working[d].nodes[c_idx].first_child_idx = eidos::EIDOS_NO_NODE;
                masked_any = true;
            }
        }
        if (!masked_any) {
            break;
        }
        for (auto &dom : working) {
            eidos::compute_merkle_hashes(dom);
            eidos::compute_simhashes(dom, interner, cfg.ignore_hashed_classes);
        }
    }

    eidos::MdrConfig page_cfg = mdr_cfg;
    page_cfg.fit_mode = eidos::FitMode::PAGE;
    page_cfg.allow_nav_chrome_containers = true;
    const auto page_cand = eidos::discover_records(working, interner, page_cfg);
    if (!page_cand.has_value() || page_cand->instances.empty()) {
        return nullptr;
    }

    auto compiled = compile_candidate_model(
        working, interner, cfg, *page_cand, seeds, labeled, "page");
    compiled->enable_iterative_full_page = true;
    compiled->regions = std::move(regions);
    for (const auto &reg : compiled->regions) {
        (void)bind_region_ref_recursive(compiled->record_schema, reg);
    }
    compiled->metadata.version_hash = eidos::compute_model_version_hash(*compiled);
    return new eidos_model{std::move(compiled)};
}

} // namespace eidos::api
