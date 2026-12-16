#include "api/fit_orchestrator.hpp"
#include "api/fit_full_page.hpp"
#include "aligner_stm.hpp"
#include "classifier.hpp"
#include "common/cetd_scorer.hpp"
#include "context/runtime_context.hpp"
#include "evaluator.hpp"
#include "eval/robust_locator.hpp"
#include "fingerprint.hpp"
#include "induction/exalg_trinity.hpp"
#include "rule_compiler.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <map>

namespace eidos::api {
namespace {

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

} // namespace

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
    align_cfg.enable_apted_alignment = cfg.enable_apted_alignment;
    align_cfg.enable_disjunctive_schemas = cfg.enable_disjunctive_schemas;
    align_cfg.enable_unordered_sibling_alignment = cfg.enable_unordered_sibling_alignment;
    align_cfg.apted_max_nodes = cfg.apted_max_nodes > 0 ? cfg.apted_max_nodes : 512;
    align_cfg.similarity_threshold = cfg.similarity_threshold;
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
    compiled->enable_apted_alignment = cfg.enable_apted_alignment;
    compiled->enable_disjunctive_schemas = cfg.enable_disjunctive_schemas;
    compiled->enable_unordered_sibling_alignment = cfg.enable_unordered_sibling_alignment;
    compiled->apted_max_nodes = cfg.apted_max_nodes > 0 ? cfg.apted_max_nodes : 512;
    compiled->enable_robust_locators = cfg.enable_robust_locators;
    compiled->enable_bipartite_slot_matching = cfg.enable_bipartite_slot_matching;
    compiled->enable_sais_suffix_array = cfg.enable_sais_suffix_array;
    compiled->enable_hdbscan_clustering = cfg.enable_hdbscan_clustering;
    compiled->enable_multipage_exalg_trinity = cfg.enable_multipage_exalg_trinity;
    compiled->enable_cetd_boilerplate_removal = cfg.enable_cetd_boilerplate_removal;
    compiled->stride = schema.is_virtual_record ? cand.stride : 1;
    compiled->is_doc_root_fallback = cand.is_doc_root_fallback;
    compiled->region_name = std::move(region_name);
    compiled->container = eidos::build_container_spec(doms, interner, cand, cfg.ignore_hashed_classes, *ctx_snap);
    if (cfg.enable_robust_locators) {
        compiled->container.robust_locators = eidos::eval::synthesize_robust_locators(
            doms, interner, cand, cfg.ignore_hashed_classes);
    }
    compiled->record_schema = std::move(schema);
    compiled->slots = std::move(slots);
    compiled->baseline = compute_baseline(doms, cand);
    compiled->metadata.slot_aliases = std::move(aliases);
    compiled->metadata.version_hash = eidos::compute_model_version_hash(*compiled);
    return compiled;
}

eidos_model_t *fit_from_flat_doms(
    std::vector<eidos::FlatDom> &doms,
    eidos::StringInterner &interner,
    const eidos_config_t &cfg) {
    if (doms.empty()) {
        return nullptr;
    }

    for (auto &dom : doms) {
        if (cfg.enable_cetd_boilerplate_removal) {
            eidos::common::prune_cetd_boilerplate(dom, interner);
        }
        eidos::compute_merkle_hashes(dom);
        eidos::compute_simhashes(dom, interner, cfg.ignore_hashed_classes);
    }

    if (cfg.enable_multipage_exalg_trinity && doms.size() >= 2) {
        doms = eidos::induction::exalg_trinity_prune_chrome(doms, interner);
        for (auto &dom : doms) {
            eidos::compute_merkle_hashes(dom);
            eidos::compute_simhashes(dom, interner, cfg.ignore_hashed_classes);
        }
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
    mdr_cfg.enable_sais_suffix_array = cfg.enable_sais_suffix_array;
    mdr_cfg.enable_hdbscan_clustering = cfg.enable_hdbscan_clustering;
    mdr_cfg.enable_cetd_boilerplate_removal = cfg.enable_cetd_boilerplate_removal;
    mdr_cfg.fit_mode = static_cast<eidos::FitMode>(cfg.fit_mode);

    if (cfg.enable_iterative_full_page) {
        return run_iterative_full_page_fit(doms, interner, cfg, mdr_cfg, seeds, labeled);
    }

    if (cfg.fit_mode == EIDOS_FIT_MODE_PAGE && cfg.enable_multipage_exalg_trinity && doms.size() >= 2) {
        eidos::MdrConfig page_cfg = mdr_cfg;
        page_cfg.fit_mode = eidos::FitMode::PAGE;
        const auto page_cand = eidos::discover_records(doms, interner, page_cfg);
        if (page_cand.has_value() && !page_cand->instances.empty()) {
            auto compiled = compile_candidate_model(
                doms, interner, cfg, *page_cand, seeds, labeled, "page");
            return new eidos_model{std::move(compiled)};
        }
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

} // namespace eidos::api
