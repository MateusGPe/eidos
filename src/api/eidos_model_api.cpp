#include "eidos.h"
#include "eidos_lxq.hpp"
#include "aligner_stm.hpp"
#include "api/api_helpers.hpp"
#include "classifier.hpp"
#include "common/c_str_utils.hpp"
#include "context/runtime_context.hpp"
#include "evaluator.hpp"
#include "fingerprint.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"
#include "model.hpp"
#include "rule_compiler.hpp"
#include "eval/inspector.hpp"
#include "rules/schema_exporter.hpp"
#include "template_emitter.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using eidos::api::is_ascii_blank;
using eidos::common::dup_cstr;

eidos::ModelBaseline compute_baseline(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::ContainerCandidate &cand) {
    eidos::ModelBaseline base;
    base.train_doc_count = static_cast<uint32_t>(doms.size());
    base.train_record_count_total = static_cast<uint32_t>(cand.instances.size());

    if (doms.empty() || cand.instances.empty()) {
        return base;
    }

    std::vector<uint32_t> per_doc_counts(doms.size(), 0);
    std::array<uint32_t, 64> bit_ones{};
    for (const auto &inst : cand.instances) {
        if (inst.doc_idx < per_doc_counts.size()) {
            per_doc_counts[inst.doc_idx] += 1;
        }
        uint64_t sig = 0;
        const auto &dom = doms[inst.doc_idx];
        for (size_t j = 0; j < inst.root_node_indices.size(); ++j) {
            const uint32_t ridx = inst.root_node_indices[j];
            if (ridx < dom.nodes.size()) {
                const uint64_t node_sh = dom.nodes[ridx].simhash;
                sig ^= (j == 0) ? node_sh : eidos::mix64(node_sh ^ static_cast<uint64_t>(j));
            }
        }
        for (int b = 0; b < 64; ++b) {
            if ((sig >> b) & 1ULL) {
                bit_ones[static_cast<size_t>(b)] += 1;
            }
        }
    }

    uint32_t min_cnt = std::numeric_limits<uint32_t>::max();
    uint32_t max_cnt = 0;
    for (uint32_t c : per_doc_counts) {
        min_cnt = std::min(min_cnt, c);
        max_cnt = std::max(max_cnt, c);
    }
    base.train_record_count_min = (min_cnt == std::numeric_limits<uint32_t>::max()) ? 0 : min_cnt;
    base.train_record_count_max = max_cnt;

    const uint32_t threshold = static_cast<uint32_t>(cand.instances.size() / 2);
    uint64_t centroid = 0;
    for (int b = 0; b < 64; ++b) {
        if (bit_ones[static_cast<size_t>(b)] > threshold) {
            centroid |= (1ULL << b);
        }
    }
    base.centroid_simhash = centroid;
    base.has_baseline = true;
    return base;
}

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
    bool preserve_page_chrome = false) noexcept {
    const eidos::FlatNode &n = dom.nodes[u];
    if (n.kind != eidos::FlatNodeKind::ELEMENT) {
        return false;
    }
    const std::string_view tag = interner.resolve(n.tag_id);
    if (tag == "script" || tag == "style" ||
        tag == "noscript" || tag == "template") {
        return true;
    }
    if (!preserve_page_chrome &&
        (tag == "head" || tag == "nav" || tag == "footer" ||
         tag == "header" || tag == "svg")) {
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

std::vector<eidos::FlatDom> make_masked_doms(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const std::vector<eidos::ContainerCandidate> &mask_cands,
    bool preserve_page_chrome = false) {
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

std::unique_ptr<eidos::CompiledModel> compile_candidate_model(
    const std::vector<eidos::FlatDom> &doms,
    const eidos::StringInterner &interner,
    const eidos_config_t &cfg,
    const eidos::ContainerCandidate &cand,
    const std::vector<std::string> &seeds,
    const std::vector<eidos::LabeledSeed> &labeled,
    std::string region_name) {
    eidos::AlignerConfig align_cfg;
    align_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;
    align_cfg.enable_wrapper_contraction = cfg.enable_wrapper_contraction;
    align_cfg.enable_partial_tree_alignment = cfg.enable_partial_tree_alignment;
    align_cfg.enable_weighted_stm = cfg.enable_weighted_stm;
    eidos::SchemaNode schema = eidos::align_records(doms, interner, cand, align_cfg);

    eidos::ClassifierConfig cls_cfg;
    cls_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;
    cls_cfg.min_slot_entropy = cfg.min_slot_entropy;
    cls_cfg.wanted_seeds = seeds;
    cls_cfg.labeled_seeds = labeled;
    cls_cfg.enable_token_lcs = cfg.enable_token_lcs;
    cls_cfg.enable_context_propagation = cfg.enable_context_propagation;
    cls_cfg.keep_all_attrs = cfg.keep_all_attrs;
    cls_cfg.deduplicate_text_mirror_attrs = cfg.deduplicate_text_mirror_attrs;

    const auto ctx_snap = eidos::RuntimeContext::resolve(cfg.context);
    std::vector<std::pair<std::string, std::string>> aliases;
    auto slots = eidos::classify_schema(
        schema, interner, cls_cfg, static_cast<uint32_t>(cand.instances.size()), &aliases, *ctx_snap);

    auto compiled = std::make_unique<eidos::CompiledModel>();
    compiled->similarity_threshold = cfg.similarity_threshold;
    compiled->simhash_max_hamming = cfg.simhash_max_hamming;
    compiled->ignore_hashed_classes = cfg.ignore_hashed_classes;
    compiled->min_slot_entropy = cfg.min_slot_entropy;
    compiled->enable_wrapper_contraction = cfg.enable_wrapper_contraction;
    compiled->enable_weighted_stm = cfg.enable_weighted_stm;
    compiled->enable_landmark_anchoring = cfg.enable_landmark_anchoring;
    compiled->stride = cand.stride;
    compiled->is_doc_root_fallback = cand.is_doc_root_fallback;
    compiled->region_name = std::move(region_name);
    compiled->container = eidos::build_container_spec(doms, interner, cand, cfg.ignore_hashed_classes, *ctx_snap);
    compiled->record_schema = std::move(schema);
    compiled->slots = std::move(slots);
    compiled->baseline = compute_baseline(doms, cand);
    compiled->metadata.slot_aliases = std::move(aliases);
    compiled->metadata.version_hash = eidos::compute_model_version_hash(*compiled);
    return compiled;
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

eidos_model_t *fit_from_flat_doms(
    std::vector<eidos::FlatDom> &doms,
    eidos::StringInterner &interner,
    const eidos_config_t &cfg) {
    if (doms.empty()) {
        return nullptr;
    }

    for (auto &dom : doms) {
        eidos::compute_merkle_hashes(dom);
        eidos::compute_simhashes(dom, interner, cfg.ignore_hashed_classes);
    }

    std::vector<std::string> seeds;
    if (cfg.wanted_seeds != nullptr && cfg.wanted_seeds_count > 0) {
        seeds.reserve(cfg.wanted_seeds_count);
        for (size_t i = 0; i < cfg.wanted_seeds_count; ++i) {
            if (cfg.wanted_seeds[i] != nullptr) {
                seeds.emplace_back(cfg.wanted_seeds[i]);
            }
        }
    }

    std::vector<eidos::LabeledSeed> labeled;
    if (cfg.labeled_seeds != nullptr && cfg.labeled_seeds_count > 0) {
        labeled.reserve(cfg.labeled_seeds_count);
        for (size_t i = 0; i < cfg.labeled_seeds_count; ++i) {
            const auto &ls = cfg.labeled_seeds[i];
            if (ls.slot_name == nullptr || ls.values == nullptr || ls.values_count == 0) {
                continue;
            }
            eidos::LabeledSeed item;
            item.slot_name = ls.slot_name;
            item.values.reserve(ls.values_count);
            for (size_t j = 0; j < ls.values_count; ++j) {
                if (ls.values[j] != nullptr) {
                    item.values.emplace_back(ls.values[j]);
                    seeds.emplace_back(ls.values[j]);
                }
            }
            if (!item.values.empty()) {
                labeled.push_back(std::move(item));
            }
        }
    }

    eidos::MdrConfig mdr_cfg;
    mdr_cfg.similarity_threshold = cfg.similarity_threshold;
    mdr_cfg.simhash_max_hamming = cfg.simhash_max_hamming;
    mdr_cfg.ignore_hashed_classes = cfg.ignore_hashed_classes;
    mdr_cfg.wanted_seeds = seeds;
    mdr_cfg.enable_dbscan_clustering = cfg.enable_dbscan_clustering;
    mdr_cfg.enable_minhash_lsh = cfg.enable_minhash_lsh;
    mdr_cfg.fit_mode = static_cast<eidos::FitMode>(cfg.fit_mode);

    if (cfg.enable_iterative_full_page) {
        return run_iterative_full_page_fit(doms, interner, cfg, mdr_cfg, seeds, labeled);
    }

    if (cfg.fit_mode == EIDOS_FIT_MODE_HYBRID || cfg.fit_mode == EIDOS_FIT_MODE_PAGE) {
        const uint32_t list_k = (cfg.fit_mode == EIDOS_FIT_MODE_HYBRID)
            ? std::max<uint32_t>(cfg.top_k_regions, 1U)
            : 8U;
        eidos::MdrConfig list_cfg = mdr_cfg;
        list_cfg.fit_mode = eidos::FitMode::LIST;
        auto list_cands = eidos::discover_top_candidates(doms, interner, list_cfg, list_k);

        eidos::MdrConfig page_cfg = mdr_cfg;
        page_cfg.fit_mode = eidos::FitMode::PAGE;
        const std::vector<eidos::FlatDom> masked_doms = make_masked_doms(doms, interner, list_cands);
        const auto page_cand = eidos::discover_records(masked_doms, interner, page_cfg);
        if (!page_cand.has_value() || page_cand->instances.empty()) {
            return nullptr;
        }
        auto compiled = compile_candidate_model(
            masked_doms, interner, cfg, *page_cand, seeds, labeled, "page");
        if (cfg.fit_mode == EIDOS_FIT_MODE_HYBRID) {
            for (size_t i = 0; i < list_cands.size(); ++i) {
                if (list_cands[i].instances.empty()) continue;
                auto reg = compile_candidate_model(
                    doms, interner, cfg, list_cands[i], seeds, labeled,
                    derive_region_name(doms, interner, list_cands[i], i));
                compiled->regions.push_back(std::move(*reg));
            }
            compiled->metadata.version_hash = eidos::compute_model_version_hash(*compiled);
        }
        return new eidos_model{std::move(compiled)};
    }

    const auto cand = eidos::discover_records(doms, interner, mdr_cfg);
    if (!cand.has_value() || cand->instances.empty()) {
        return nullptr;
    }

    if (cand->is_doc_root_fallback) {
        eidos::MdrConfig list_cfg = mdr_cfg;
        list_cfg.fit_mode = eidos::FitMode::LIST;
        auto list_cands = eidos::discover_top_candidates(doms, interner, list_cfg, 8);
        if (!list_cands.empty()) {
            const std::vector<eidos::FlatDom> masked_doms = make_masked_doms(doms, interner, list_cands);
            auto compiled = compile_candidate_model(
                masked_doms, interner, cfg, *cand, seeds, labeled, "page");
            return new eidos_model{std::move(compiled)};
        }
    }

    // Cross-layout clustering: if multi-doc discovery picked a shared secondary list
    // (e.g. a language/nav picker) that is NOT the primary top-1 container on any
    // individual doc, partition docs by their per-doc top-1 container.
    if (doms.size() >= 2 && !cand->is_doc_root_fallback &&
        (cfg.fit_mode == EIDOS_FIT_MODE_AUTO || cfg.fit_mode == EIDOS_FIT_MODE_LIST)) {
        const std::string multi_name = derive_region_name(doms, interner, *cand, 0);
        std::map<std::string, std::vector<size_t>> by_top1;
        bool multi_is_any_top1 = false;
        for (size_t d = 0; d < doms.size(); ++d) {
            std::vector<eidos::FlatDom> one_dom = {doms[d]};
            const auto one_cand = eidos::discover_records(one_dom, interner, mdr_cfg);
            if (!one_cand.has_value() || one_cand->instances.empty() || one_cand->is_doc_root_fallback) {
                continue;
            }
            const std::string one_name = derive_region_name(one_dom, interner, *one_cand, 0);
            if (one_name == multi_name) {
                multi_is_any_top1 = true;
                break;
            }
            by_top1[one_name].push_back(d);
        }
        if (!multi_is_any_top1 && by_top1.size() > 1) {
            std::vector<std::vector<size_t>> layout_clusters;
            layout_clusters.reserve(by_top1.size());
            for (auto &[k, idxs] : by_top1) {
                layout_clusters.push_back(std::move(idxs));
            }
            std::stable_sort(
                layout_clusters.begin(),
                layout_clusters.end(),
                [](const std::vector<size_t> &a, const std::vector<size_t> &b) {
                    return a.size() > b.size();
                });

            auto build_sub_doms = [&](const std::vector<size_t> &idxs) {
                std::vector<eidos::FlatDom> sub;
                sub.reserve(idxs.size());
                for (size_t idx : idxs) {
                    sub.push_back(doms[idx]);
                }
                return sub;
            };

            const std::vector<eidos::FlatDom> primary_doms = build_sub_doms(layout_clusters[0]);
            const auto primary_cand = eidos::discover_records(primary_doms, interner, mdr_cfg);
            if (primary_cand.has_value() && !primary_cand->instances.empty()) {
                auto compiled = compile_candidate_model(
                    primary_doms, interner, cfg, *primary_cand, seeds, labeled,
                    derive_region_name(primary_doms, interner, *primary_cand, 0));
                for (size_t c = 1; c < layout_clusters.size() && c <= 4; ++c) {
                    const std::vector<eidos::FlatDom> sub_doms = build_sub_doms(layout_clusters[c]);
                    const auto sub_cand = eidos::discover_records(sub_doms, interner, mdr_cfg);
                    if (!sub_cand.has_value() || sub_cand->instances.empty()) {
                        continue;
                    }
                    auto reg = compile_candidate_model(
                        sub_doms, interner, cfg, *sub_cand, seeds, labeled,
                        "cluster_" + std::to_string(c));
                    compiled->regions.push_back(std::move(*reg));
                }
                if (!compiled->regions.empty()) {
                    compiled->metadata.version_hash = eidos::compute_model_version_hash(*compiled);
                }
                return new eidos_model{std::move(compiled)};
            }
        }
    }

    auto compiled = compile_candidate_model(
        doms, interner, cfg, *cand, seeds, labeled,
        derive_region_name(doms, interner, *cand, 0));

    if (cfg.top_k_regions > 1 && !cand->is_doc_root_fallback) {
        auto top_cands = eidos::discover_top_candidates(doms, interner, mdr_cfg, cfg.top_k_regions);
        for (size_t i = 1; i < top_cands.size(); ++i) {
            if (top_cands[i].instances.empty()) continue;
            auto reg = compile_candidate_model(
                doms, interner, cfg, top_cands[i], seeds, labeled,
                derive_region_name(doms, interner, top_cands[i], i));
            compiled->regions.push_back(std::move(*reg));
        }
    }

    // Multi-template clustering: if primary candidate didn't cover all docs, induce cluster models for uncovered layouts
    if (doms.size() >= 2 && !cand->is_doc_root_fallback) {
        std::vector<size_t> uncovered;
        for (size_t d = 0; d < doms.size(); ++d) {
            if (d >= cand->container_node_per_doc.size() ||
                cand->container_node_per_doc[d] == eidos::EIDOS_NO_NODE) {
                uncovered.push_back(d);
            }
        }
        size_t cluster_id = 1;
        while (!uncovered.empty() && cluster_id <= 4) {
            std::vector<eidos::FlatDom> sub_doms;
            sub_doms.reserve(uncovered.size());
            for (size_t d : uncovered) {
                sub_doms.push_back(doms[d]);
            }
            const auto sub_cand = eidos::discover_records(sub_doms, interner, mdr_cfg);
            if (!sub_cand.has_value() || sub_cand->instances.empty()) {
                break;
            }
            auto reg = compile_candidate_model(
                sub_doms, interner, cfg, *sub_cand, seeds, labeled,
                "cluster_" + std::to_string(cluster_id++));
            compiled->regions.push_back(std::move(*reg));

            std::vector<size_t> next_uncovered;
            for (size_t i = 0; i < uncovered.size(); ++i) {
                if (i >= sub_cand->container_node_per_doc.size() ||
                    sub_cand->container_node_per_doc[i] == eidos::EIDOS_NO_NODE) {
                    next_uncovered.push_back(uncovered[i]);
                }
            }
            if (next_uncovered.size() == uncovered.size()) {
                break;
            }
            uncovered = std::move(next_uncovered);
        }
    }

    if (!compiled->regions.empty()) {
        compiled->metadata.version_hash = eidos::compute_model_version_hash(*compiled);
    }

    return new eidos_model{std::move(compiled)};
}

eidos::DiagConfig to_cpp_diag_cfg(const eidos_diag_config_t *diag_cfg) noexcept {
    const eidos_diag_config_t eff = (diag_cfg != nullptr) ? *diag_cfg : eidos_default_diag_config();
    eidos::DiagConfig out;
    out.min_required_fill_rate = eff.min_required_fill_rate;
    out.min_type_conformance = eff.min_type_conformance;
    out.max_simhash_hamming = eff.max_simhash_hamming;
    out.min_record_count = eff.min_record_count;
    out.max_cardinality_drop_ratio = eff.max_cardinality_drop_ratio;
    return out;
}

} // namespace

extern "C" {

eidos_config_t eidos_default_config(void) {
    eidos_config_t cfg{};
    cfg.similarity_threshold = 0.65f;
    cfg.simhash_max_hamming = 12;
    cfg.ignore_hashed_classes = true;
    cfg.min_slot_entropy = 0.05f;
    cfg.wanted_seeds = nullptr;
    cfg.wanted_seeds_count = 0;
    cfg.labeled_seeds = nullptr;
    cfg.labeled_seeds_count = 0;
    cfg.enable_wrapper_contraction = true;
    cfg.enable_dbscan_clustering = true;
    cfg.enable_token_lcs = true;
    cfg.enable_partial_tree_alignment = true;
    cfg.enable_minhash_lsh = true;
    cfg.enable_weighted_stm = true;
    cfg.enable_landmark_anchoring = true;
    cfg.enable_context_propagation = true;
    cfg.fit_mode = EIDOS_FIT_MODE_AUTO;
    cfg.top_k_regions = 1;
    cfg.keep_all_attrs = false;
    cfg.context = nullptr;
    cfg.enable_css_canonicalization = false;
    cfg.css_buffers = nullptr;
    cfg.css_lens = nullptr;
    cfg.css_buffers_count = 0;
    cfg.css_store = nullptr;
    cfg.css_config = nullptr;
    cfg.enable_iterative_full_page = false;
    cfg.deduplicate_text_mirror_attrs = true;
    return cfg;
}

namespace {

bool should_canonicalize_css(const eidos_config_t &cfg) noexcept {
    return cfg.enable_css_canonicalization ||
           (cfg.css_buffers_count > 0 && cfg.css_buffers != nullptr) ||
           (cfg.css_store != nullptr);
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
void prepare_fit_css(
    const eidos_config_t &cfg,
    std::span<const Document *const> docs,
    std::span<eidos::FlatDom> doms,
    eidos::StringInterner &interner,
    eidos::css::CssAnalyzeConfig &out_cfg,
    eidos::css::CssSignatureStore &out_store) {
    eidos::api::canonicalize_fit_doms(
        cfg.css_buffers, cfg.css_lens, cfg.css_buffers_count,
        cfg.css_store, cfg.css_config, docs, doms, interner, out_cfg, out_store);
    if (cfg.css_store != nullptr && !cfg.css_store->impl.groups.empty()) {
        out_store = cfg.css_store->impl;
    }
}

void maybe_canonicalize_extract(
    const eidos::CompiledModel &model,
    const eidos_extract_options_t *opts,
    const Document &doc,
    eidos::FlatDom &flat,
    eidos::StringInterner &interner) {
    const bool has_opt_css = opts != nullptr &&
                             ((opts->css_buffers_count > 0 && opts->css_buffers != nullptr) ||
                              opts->css_store != nullptr);
    if (!model.enable_css_canonicalization && !has_opt_css) {
        return;
    }
    const eidos::css::CssSignatureStore *ref_store =
        (opts != nullptr && opts->css_store != nullptr)
            ? &opts->css_store->impl
            : (model.enable_css_canonicalization ? &model.css_store : nullptr);
    const eidos::css::CssAnalyzeConfig css_cfg =
        (opts != nullptr && opts->css_config != nullptr)
            ? eidos::api::to_cpp_css_cfg(opts->css_config)
            : model.css_config;
    const char **bufs = (opts != nullptr) ? opts->css_buffers : nullptr;
    const size_t *lens = (opts != nullptr) ? opts->css_lens : nullptr;
    const size_t cnt = (opts != nullptr) ? opts->css_buffers_count : 0;
    eidos::api::canonicalize_single_dom(bufs, lens, cnt, ref_store, css_cfg, doc, flat, interner);
}
#endif

inline void apply_extract_options(
    eidos::eval::EvalWorkspace &ws,
    const eidos_extract_options_t *opts) noexcept {
#if EIDOS_HAS_VALUE_NORMALIZATION
    ws.normalize_values = (opts != nullptr) && opts->normalize_values;
    ws.base_url = (opts != nullptr && opts->base_url != nullptr)
        ? std::string_view(opts->base_url)
        : std::string_view{};
#else
    (void)opts;
    ws.normalize_values = false;
    ws.base_url = {};
#endif
}

char *extract_doc_json_impl(
    const eidos_model_t *model,
    const Document &doc,
    const eidos_extract_options_t *opts) {
    auto &scratch = eidos::api::thread_extract_scratch();
    if (!eidos::ingest_document(doc, scratch.interner, scratch.flat, scratch.ingest)) {
        return dup_cstr("{\"records\":[]}");
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    maybe_canonicalize_extract(*model->compiled, opts, doc, scratch.flat, scratch.interner);
#else
    (void)opts;
#endif
    apply_extract_options(scratch.eval_ws, opts);
    return dup_cstr(eidos::extract_to_json_into(
        *model->compiled, scratch.flat, scratch.interner, scratch.eval_ws));
}

char *extract_doc_diag_impl(
    const eidos_model_t *model,
    const Document &doc,
    const eidos_extract_options_t *opts) {
    const eidos_diag_config_t *diag_cfg = (opts != nullptr) ? opts->diag_cfg : nullptr;
    auto &scratch = eidos::api::thread_extract_scratch();
    if (!eidos::ingest_document(doc, scratch.interner, scratch.flat, scratch.ingest)) {
        return dup_cstr(eidos::build_unhealthy_diag_json(*model->compiled, "ingest_failed"));
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    maybe_canonicalize_extract(*model->compiled, opts, doc, scratch.flat, scratch.interner);
#endif
    return dup_cstr(eidos::extract_with_diagnostics_json(
        *model->compiled, scratch.flat, scratch.interner, to_cpp_diag_cfg(diag_cfg)));
}

} // namespace

eidos_model_t *eidos_fit_html(
    const char **html_docs,
    const size_t *html_lens,
    size_t doc_count,
    const eidos_config_t *cfg) {
    if (html_docs == nullptr || html_lens == nullptr || doc_count == 0) {
        return nullptr;
    }
    try {
        const eidos_config_t eff_cfg = (cfg != nullptr) ? *cfg : eidos_default_config();
        const bool use_css = should_canonicalize_css(eff_cfg);
        eidos::StringInterner interner;
        std::vector<eidos::FlatDom> doms;
        std::vector<Document> parsed_docs;
        doms.reserve(doc_count);
        if (use_css) {
            parsed_docs.reserve(doc_count);
        }

        for (size_t i = 0; i < doc_count; ++i) {
            if (html_docs[i] == nullptr || html_lens[i] == 0) {
                continue;
            }
            const std::string_view sv(html_docs[i], html_lens[i]);
            if (is_ascii_blank(sv)) {
                continue;
            }
            Document doc;
            if (!doc.parseMemory(sv) || !doc.isValid()) {
                continue;
            }
            eidos::FlatDom flat;
            if (eidos::ingest_document(doc, interner, flat)) {
                doms.push_back(std::move(flat));
                if (use_css) {
                    parsed_docs.push_back(std::move(doc));
                }
            }
        }

#ifdef EIDOS_HAS_CSS_SIGNATURES
        eidos::css::CssAnalyzeConfig css_cfg;
        eidos::css::CssSignatureStore css_store;
        if (use_css && !doms.empty()) {
            std::vector<const Document *> doc_ptrs;
            doc_ptrs.reserve(parsed_docs.size());
            for (const auto &d : parsed_docs) {
                doc_ptrs.push_back(&d);
            }
            prepare_fit_css(eff_cfg, doc_ptrs, doms, interner, css_cfg, css_store);
        }
#endif
        eidos_model_t *model = fit_from_flat_doms(doms, interner, eff_cfg);
#ifdef EIDOS_HAS_CSS_SIGNATURES
        if (use_css && model != nullptr && model->compiled != nullptr) {
            model->compiled->enable_css_canonicalization = true;
            model->compiled->css_config = std::move(css_cfg);
            model->compiled->css_store = std::move(css_store);
        }
#endif
        return model;
    } catch (...) {
        return nullptr;
    }
}

eidos_model_t *eidos_fit_trees(
    const lq_document_t *const *docs,
    size_t doc_count,
    const eidos_config_t *cfg) {
    if (docs == nullptr || doc_count == 0) {
        return nullptr;
    }
    try {
        const eidos_config_t eff_cfg = (cfg != nullptr) ? *cfg : eidos_default_config();
        const bool use_css = should_canonicalize_css(eff_cfg);
        eidos::StringInterner interner;
        std::vector<eidos::FlatDom> doms;
        std::vector<const Document *> doc_ptrs;
        doms.reserve(doc_count);
        if (use_css) {
            doc_ptrs.reserve(doc_count);
        }

        for (size_t i = 0; i < doc_count; ++i) {
            if (docs[i] == nullptr || docs[i]->doc == nullptr || !docs[i]->doc->isValid()) {
                continue;
            }
            eidos::FlatDom flat;
            if (eidos::ingest_document(*docs[i]->doc, interner, flat)) {
                doms.push_back(std::move(flat));
                if (use_css) {
                    doc_ptrs.push_back(docs[i]->doc);
                }
            }
        }

#ifdef EIDOS_HAS_CSS_SIGNATURES
        eidos::css::CssAnalyzeConfig css_cfg;
        eidos::css::CssSignatureStore css_store;
        if (use_css && !doms.empty()) {
            prepare_fit_css(eff_cfg, doc_ptrs, doms, interner, css_cfg, css_store);
        }
#endif
        eidos_model_t *model = fit_from_flat_doms(doms, interner, eff_cfg);
#ifdef EIDOS_HAS_CSS_SIGNATURES
        if (use_css && model != nullptr && model->compiled != nullptr) {
            model->compiled->enable_css_canonicalization = true;
            model->compiled->css_config = std::move(css_cfg);
            model->compiled->css_store = std::move(css_store);
        }
#endif
        return model;
    } catch (...) {
        return nullptr;
    }
}

eidos_extract_options_t eidos_default_extract_options(void) {
    eidos_extract_options_t opts{};
    opts.css_buffers = nullptr;
    opts.css_lens = nullptr;
    opts.css_buffers_count = 0;
    opts.css_store = nullptr;
    opts.css_config = nullptr;
    opts.diag_cfg = nullptr;
    opts.normalize_values = false;
    opts.base_url = nullptr;
    return opts;
}

char *eidos_extract_html_json(const eidos_model_t *model, const char *html, size_t len) {
    return eidos_extract_html_with_options(model, html, len, nullptr);
}

char *eidos_extract_tree_json(const eidos_model_t *model, const lq_document_t *doc) {
    return eidos_extract_tree_with_options(model, doc, nullptr);
}

char *eidos_extract_html_with_options(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr || html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        if (is_ascii_blank(sv)) {
            return dup_cstr("{\"records\":[]}");
        }
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return dup_cstr("{\"records\":[]}");
        }
        return extract_doc_json_impl(model, doc, opts);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_extract_tree_with_options(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr ||
        doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        return extract_doc_json_impl(model, *doc->doc, opts);
    } catch (...) {
        return nullptr;
    }
}

eidos_diag_config_t eidos_default_diag_config(void) {
    eidos_diag_config_t cfg{};
    cfg.min_required_fill_rate = 0.90f;
    cfg.min_type_conformance = 0.80f;
    cfg.max_simhash_hamming = 0;
    cfg.min_record_count = 1;
    cfg.max_cardinality_drop_ratio = 0.0f;
    return cfg;
}

char *eidos_extract_html_with_diag(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_diag_config_t *diag_cfg) {
    eidos_extract_options_t opts = eidos_default_extract_options();
    opts.diag_cfg = diag_cfg;
    return eidos_extract_html_with_diag_options(model, html, len, &opts);
}

char *eidos_extract_tree_with_diag(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_diag_config_t *diag_cfg) {
    eidos_extract_options_t opts = eidos_default_extract_options();
    opts.diag_cfg = diag_cfg;
    return eidos_extract_tree_with_diag_options(model, doc, &opts);
}

char *eidos_extract_html_with_diag_options(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr || html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        if (is_ascii_blank(sv)) {
            return dup_cstr(eidos::build_unhealthy_diag_json(*model->compiled, "blank_html"));
        }
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return dup_cstr(eidos::build_unhealthy_diag_json(*model->compiled, "invalid_html"));
        }
        return extract_doc_diag_impl(model, doc, opts);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_extract_tree_with_diag_options(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts) {
    if (model == nullptr || model->compiled == nullptr ||
        doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        return extract_doc_diag_impl(model, *doc->doc, opts);
    } catch (...) {
        return nullptr;
    }
}

char *eidos_emit_template(const eidos_model_t *model, eidos_template_dialect_t dialect) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    if (dialect != EIDOS_TEMPLATE_JINJA2 && dialect != EIDOS_TEMPLATE_MUSTACHE) {
        return nullptr;
    }
    try {
        return dup_cstr(eidos::emit_template(*model->compiled, dialect));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_save_rules_json(const eidos_model_t *model) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    try {
        return dup_cstr(eidos::save_rules_json(*model->compiled));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_export_xsel2_spec(const eidos_model_t *model) {
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    try {
        return dup_cstr(eidos::export_xsel2_spec(*model->compiled));
    } catch (...) {
        return nullptr;
    }
}

char *eidos_export_schema(const eidos_model_t *model, eidos_schema_format_t format) {
#if !EIDOS_HAS_SCHEMA_EXPORT
    (void)model;
    (void)format;
    return nullptr;
#else
    if (model == nullptr || model->compiled == nullptr) {
        return nullptr;
    }
    try {
        auto fmt = eidos::rules::SchemaExportFormat::JSON_SCHEMA;
        if (format == EIDOS_SCHEMA_PYDANTIC) {
            fmt = eidos::rules::SchemaExportFormat::PYDANTIC;
        } else if (format == EIDOS_SCHEMA_TYPESCRIPT) {
            fmt = eidos::rules::SchemaExportFormat::TYPESCRIPT;
        }
        return dup_cstr(eidos::rules::export_model_schema(*model->compiled, fmt));
    } catch (...) {
        return nullptr;
    }
#endif
}

namespace {

char *inspect_doc_impl(
    const eidos_model_t *model,
    const Document &doc,
    const eidos_extract_options_t *opts) {
    auto &scratch = eidos::api::thread_extract_scratch();
    if (!eidos::ingest_document(doc, scratch.interner, scratch.flat, scratch.ingest)) {
        return nullptr;
    }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    maybe_canonicalize_extract(*model->compiled, opts, doc, scratch.flat, scratch.interner);
#else
    (void)opts;
#endif
    return dup_cstr(eidos::eval::inspect_dom_html(*model->compiled, scratch.flat, scratch.interner));
}

} // namespace

char *eidos_inspect_html(
    const eidos_model_t *model,
    const char *html,
    size_t len,
    const eidos_extract_options_t *opts) {
#if !EIDOS_HAS_INSPECT_OVERLAY
    (void)model;
    (void)html;
    (void)len;
    (void)opts;
    return nullptr;
#else
    if (model == nullptr || model->compiled == nullptr || html == nullptr || len == 0) {
        return nullptr;
    }
    try {
        const std::string_view sv(html, len);
        Document doc;
        if (!doc.parseMemory(sv) || !doc.isValid()) {
            return nullptr;
        }
        return inspect_doc_impl(model, doc, opts);
    } catch (...) {
        return nullptr;
    }
#endif
}

char *eidos_inspect_tree(
    const eidos_model_t *model,
    const lq_document_t *doc,
    const eidos_extract_options_t *opts) {
#if !EIDOS_HAS_INSPECT_OVERLAY
    (void)model;
    (void)doc;
    (void)opts;
    return nullptr;
#else
    if (model == nullptr || model->compiled == nullptr ||
        doc == nullptr || doc->doc == nullptr || !doc->doc->isValid()) {
        return nullptr;
    }
    try {
        return inspect_doc_impl(model, *doc->doc, opts);
    } catch (...) {
        return nullptr;
    }
#endif
}

eidos_model_t *eidos_load_rules_json(const char *rules_json, size_t len) {
    if (rules_json == nullptr || len == 0) {
        return nullptr;
    }
    try {
        auto compiled = eidos::load_rules_json(std::string_view(rules_json, len));
        if (!compiled) {
            return nullptr;
        }
        return new eidos_model{std::move(compiled)};
    } catch (...) {
        return nullptr;
    }
}

eidos_model_t *eidos_bind_slots(
    const eidos_model_t *model,
    const char *mapping_json,
    size_t len) {
    if (model == nullptr || model->compiled == nullptr || mapping_json == nullptr || len == 0) {
        return nullptr;
    }
    try {
        auto bound = eidos::bind_slots(*model->compiled, std::string_view(mapping_json, len));
        if (!bound) {
            return nullptr;
        }
        return new eidos_model{std::move(bound)};
    } catch (...) {
        return nullptr;
    }
}

} // extern "C"
