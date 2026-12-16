#pragma once

#include "eidos.h"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.h"
#endif

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace eidos_py {

struct PyFitConfig {
    float similarity_threshold;
    uint8_t simhash_max_hamming;
    bool ignore_hashed_classes;
    float min_slot_entropy;
    std::vector<std::string> wanted_seeds;
    std::map<std::string, std::vector<std::string>> labeled_seeds;
    bool enable_wrapper_contraction;
    bool enable_dbscan_clustering;
    bool enable_token_lcs;
    bool enable_partial_tree_alignment;
    bool enable_minhash_lsh;
    bool enable_weighted_stm;
    bool enable_landmark_anchoring;
    bool enable_context_propagation;
    eidos_fit_mode_t fit_mode;
    uint32_t top_k_regions;
    bool keep_all_attrs;
    bool enable_css_canonicalization;
    bool enable_iterative_full_page;
    bool deduplicate_text_mirror_attrs;
    bool enable_apted_alignment;
    bool enable_disjunctive_schemas;
    bool enable_unordered_sibling_alignment;
    uint32_t apted_max_nodes;
    bool enable_robust_locators;
    bool enable_bipartite_slot_matching;
    bool enable_sais_suffix_array;
    bool enable_hdbscan_clustering;
    bool enable_multipage_exalg_trinity;
    bool enable_cetd_boilerplate_removal;

    PyFitConfig() {
        const eidos_config_t d = eidos_default_config();
        similarity_threshold = d.similarity_threshold;
        simhash_max_hamming = d.simhash_max_hamming;
        ignore_hashed_classes = d.ignore_hashed_classes;
        min_slot_entropy = d.min_slot_entropy;
        enable_wrapper_contraction = d.enable_wrapper_contraction;
        enable_dbscan_clustering = d.enable_dbscan_clustering;
        enable_token_lcs = d.enable_token_lcs;
        enable_partial_tree_alignment = d.enable_partial_tree_alignment;
        enable_minhash_lsh = d.enable_minhash_lsh;
        enable_weighted_stm = d.enable_weighted_stm;
        enable_landmark_anchoring = d.enable_landmark_anchoring;
        enable_context_propagation = d.enable_context_propagation;
        fit_mode = d.fit_mode;
        top_k_regions = d.top_k_regions;
        keep_all_attrs = d.keep_all_attrs;
        enable_css_canonicalization = d.enable_css_canonicalization;
        enable_iterative_full_page = d.enable_iterative_full_page;
        deduplicate_text_mirror_attrs = d.deduplicate_text_mirror_attrs;
        enable_apted_alignment = d.enable_apted_alignment;
        enable_disjunctive_schemas = d.enable_disjunctive_schemas;
        enable_unordered_sibling_alignment = d.enable_unordered_sibling_alignment;
        apted_max_nodes = d.apted_max_nodes;
        enable_robust_locators = d.enable_robust_locators;
        enable_bipartite_slot_matching = d.enable_bipartite_slot_matching;
        enable_sais_suffix_array = d.enable_sais_suffix_array;
        enable_hdbscan_clustering = d.enable_hdbscan_clustering;
        enable_multipage_exalg_trinity = d.enable_multipage_exalg_trinity;
        enable_cetd_boilerplate_removal = d.enable_cetd_boilerplate_removal;
    }
};

struct PreparedFitConfig {
    eidos_config_t cfg;
    std::vector<const char *> seed_ptrs;
    std::vector<std::vector<const char *>> labeled_val_ptrs;
    std::vector<eidos_labeled_seed_t> labeled_structs;

    explicit PreparedFitConfig(const PyFitConfig &in) : cfg(eidos_default_config()) {
        cfg.similarity_threshold = in.similarity_threshold;
        cfg.simhash_max_hamming = in.simhash_max_hamming;
        cfg.ignore_hashed_classes = in.ignore_hashed_classes;
        cfg.min_slot_entropy = in.min_slot_entropy;
        cfg.enable_wrapper_contraction = in.enable_wrapper_contraction;
        cfg.enable_dbscan_clustering = in.enable_dbscan_clustering;
        cfg.enable_token_lcs = in.enable_token_lcs;
        cfg.enable_partial_tree_alignment = in.enable_partial_tree_alignment;
        cfg.enable_minhash_lsh = in.enable_minhash_lsh;
        cfg.enable_weighted_stm = in.enable_weighted_stm;
        cfg.enable_landmark_anchoring = in.enable_landmark_anchoring;
        cfg.enable_context_propagation = in.enable_context_propagation;
        cfg.fit_mode = in.fit_mode;
        cfg.top_k_regions = in.top_k_regions;
        cfg.keep_all_attrs = in.keep_all_attrs;
        cfg.enable_css_canonicalization = in.enable_css_canonicalization;
        cfg.enable_iterative_full_page = in.enable_iterative_full_page;
        cfg.deduplicate_text_mirror_attrs = in.deduplicate_text_mirror_attrs;
        cfg.enable_apted_alignment = in.enable_apted_alignment;
        cfg.enable_disjunctive_schemas = in.enable_disjunctive_schemas;
        cfg.enable_unordered_sibling_alignment = in.enable_unordered_sibling_alignment;
        cfg.apted_max_nodes = in.apted_max_nodes;
        cfg.enable_robust_locators = in.enable_robust_locators;
        cfg.enable_bipartite_slot_matching = in.enable_bipartite_slot_matching;
        cfg.enable_sais_suffix_array = in.enable_sais_suffix_array;
        cfg.enable_hdbscan_clustering = in.enable_hdbscan_clustering;
        cfg.enable_multipage_exalg_trinity = in.enable_multipage_exalg_trinity;
        cfg.enable_cetd_boilerplate_removal = in.enable_cetd_boilerplate_removal;

        seed_ptrs.reserve(in.wanted_seeds.size());
        for (const auto &s : in.wanted_seeds) {
            seed_ptrs.push_back(s.c_str());
        }
        cfg.wanted_seeds = seed_ptrs.empty() ? nullptr : seed_ptrs.data();
        cfg.wanted_seeds_count = seed_ptrs.size();

        labeled_val_ptrs.reserve(in.labeled_seeds.size());
        labeled_structs.reserve(in.labeled_seeds.size());
        for (const auto &[k, vals] : in.labeled_seeds) {
            std::vector<const char *> vptrs;
            vptrs.reserve(vals.size());
            for (const auto &v : vals) {
                vptrs.push_back(v.c_str());
            }
            labeled_val_ptrs.push_back(std::move(vptrs));
            eidos_labeled_seed_t ls{};
            ls.slot_name = k.c_str();
            ls.values = labeled_val_ptrs.back().empty() ? nullptr : labeled_val_ptrs.back().data();
            ls.values_count = labeled_val_ptrs.back().size();
            labeled_structs.push_back(ls);
        }
        cfg.labeled_seeds = labeled_structs.empty() ? nullptr : labeled_structs.data();
        cfg.labeled_seeds_count = labeled_structs.size();
    }
};

struct PyDiagConfig {
    float min_required_fill_rate;
    float min_type_conformance;
    uint8_t max_simhash_hamming;
    uint32_t min_record_count;
    float max_cardinality_drop_ratio;

    PyDiagConfig() {
        const eidos_diag_config_t d = eidos_default_diag_config();
        min_required_fill_rate = d.min_required_fill_rate;
        min_type_conformance = d.min_type_conformance;
        max_simhash_hamming = d.max_simhash_hamming;
        min_record_count = d.min_record_count;
        max_cardinality_drop_ratio = d.max_cardinality_drop_ratio;
    }

    [[nodiscard]] eidos_diag_config_t to_c() const noexcept {
        eidos_diag_config_t d = eidos_default_diag_config();
        d.min_required_fill_rate = min_required_fill_rate;
        d.min_type_conformance = min_type_conformance;
        d.max_simhash_hamming = max_simhash_hamming;
        d.min_record_count = min_record_count;
        d.max_cardinality_drop_ratio = max_cardinality_drop_ratio;
        return d;
    }
};

struct PyDistillConfig {
    uint32_t top_k_containers;
    uint32_t max_instances_per_container;
    uint32_t max_text_chars;
    size_t max_output_bytes;
    bool ignore_hashed_classes;
    eidos_distill_format_t format;
    bool enable_css_canonicalization;
    bool enable_cetd_boilerplate_removal;

    PyDistillConfig() {
        const eidos_distill_config_t d = eidos_default_distill_config();
        top_k_containers = d.top_k_containers;
        max_instances_per_container = d.max_instances_per_container;
        max_text_chars = d.max_text_chars;
        max_output_bytes = d.max_output_bytes;
        ignore_hashed_classes = d.ignore_hashed_classes;
        format = d.format;
        enable_css_canonicalization = d.enable_css_canonicalization;
        enable_cetd_boilerplate_removal = d.enable_cetd_boilerplate_removal;
    }

    [[nodiscard]] eidos_distill_config_t to_c() const noexcept {
        eidos_distill_config_t d = eidos_default_distill_config();
        d.top_k_containers = top_k_containers;
        d.max_instances_per_container = max_instances_per_container;
        d.max_text_chars = max_text_chars;
        d.max_output_bytes = max_output_bytes;
        d.ignore_hashed_classes = ignore_hashed_classes;
        d.format = format;
        d.enable_css_canonicalization = enable_css_canonicalization;
        d.enable_cetd_boilerplate_removal = enable_cetd_boilerplate_removal;
        return d;
    }
};

#ifdef EIDOS_HAS_CSS_SIGNATURES
struct PyCssConfig {
    float min_prop_jaccard;
    uint8_t max_simhash_hamming;
    bool include_inline_styles;
    bool resolve_local_links;
    std::string base_dir;
    bool detect_minified;

    PyCssConfig() {
        const eidos_css_config_t d = eidos_css_default_config();
        min_prop_jaccard = d.min_prop_jaccard;
        max_simhash_hamming = d.max_simhash_hamming;
        include_inline_styles = d.include_inline_styles;
        resolve_local_links = d.resolve_local_links;
        if (d.base_dir) base_dir = d.base_dir;
        detect_minified = d.detect_minified;
    }

    [[nodiscard]] eidos_css_config_t to_c() const noexcept {
        eidos_css_config_t d = eidos_css_default_config();
        d.min_prop_jaccard = min_prop_jaccard;
        d.max_simhash_hamming = max_simhash_hamming;
        d.include_inline_styles = include_inline_styles;
        d.resolve_local_links = resolve_local_links;
        d.base_dir = base_dir.empty() ? nullptr : base_dir.c_str();
        d.detect_minified = detect_minified;
        return d;
    }
};
#endif

} // namespace eidos_py
