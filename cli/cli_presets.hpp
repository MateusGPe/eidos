#pragma once

#include "cli_options.hpp"
#include "eidos.h"

#include <array>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace eidos_cli {

struct PresetFitSpec {
    std::optional<eidos_fit_mode_t> fit_mode;
    std::optional<uint32_t> top_k_regions;
    std::optional<float> similarity_threshold;
    std::optional<uint8_t> simhash_max_hamming;
    std::optional<float> min_slot_entropy;
    std::optional<bool> ignore_hashed_classes;
    std::optional<bool> keep_all_attrs;
    std::optional<bool> enable_iterative_full_page;
    std::optional<bool> enable_minhash_lsh;
    std::optional<bool> enable_weighted_stm;
    std::optional<bool> enable_context_propagation;
    std::optional<bool> enable_apted_alignment;
    std::optional<bool> enable_disjunctive_schemas;
    std::optional<bool> enable_unordered_sibling_alignment;
    std::optional<bool> enable_robust_locators;
    std::optional<bool> enable_bipartite_slot_matching;
    std::optional<bool> enable_sais_suffix_array;
    std::optional<bool> enable_hdbscan_clustering;
    std::optional<bool> enable_multipage_exalg_trinity;
    std::optional<bool> enable_cetd_boilerplate_removal;
};

struct PresetExtractSpec {
    std::optional<bool> strict;
    std::optional<bool> diagnostics;
    std::optional<bool> normalize_values;
    std::optional<bool> bipartite_slot_matching;
    std::optional<float> min_required_fill_rate;
    std::optional<float> min_type_conformance;
    std::optional<uint8_t> max_simhash_hamming;
    std::optional<uint32_t> min_record_count;
    std::optional<float> max_cardinality_drop_ratio;
};

struct PresetDistillSpec {
    std::optional<uint32_t> top_k_containers;
    std::optional<uint32_t> max_instances_per_container;
    std::optional<uint32_t> max_text_chars;
    std::optional<size_t> max_output_bytes;
    std::optional<bool> ignore_hashed_classes;
    std::optional<bool> enable_cetd_boilerplate_removal;
};

struct PresetSpec {
    std::string_view name;
    std::string_view description;
    std::string_view summary_commands;
    PresetFitSpec fit;
    PresetExtractSpec extract;
    PresetDistillSpec distill;
    std::span<const std::string_view> context_sets;
    bool css_canonicalize = false;
};

inline std::span<const PresetSpec> all_presets() {
    static constexpr std::array<std::string_view, 1> kStrictContextSets = {
        "type_inference_min_ratio=0.85"
    };

    static const std::array<PresetSpec, 8> kPresets = []() {
        PresetSpec p_default{};
        p_default.name = "default";
        p_default.description = "Built-in balanced defaults across induction, extraction, and distillation";
        p_default.summary_commands = "fit, run, extract, distill, export-selectors, inspect";

        PresetSpec p_catalog{};
        p_catalog.name = "catalog";
        p_catalog.description = "Repeating listing/product cards with multi-region support and normalization";
        p_catalog.summary_commands = "fit, run, extract, distill, export-selectors";
        p_catalog.fit.fit_mode = EIDOS_FIT_MODE_LIST;
        p_catalog.fit.top_k_regions = 3;
        p_catalog.fit.min_slot_entropy = 0.05f;
        p_catalog.extract.normalize_values = true;
        p_catalog.extract.min_required_fill_rate = 0.85f;
        p_catalog.distill.top_k_containers = 5;
        p_catalog.distill.max_instances_per_container = 2;

        PresetSpec p_article{};
        p_article.name = "article";
        p_article.description = "Detail/article pages with EXALG/Trinity chrome pruning and CETD boilerplate removal";
        p_article.summary_commands = "fit, run, distill, export-selectors";
        p_article.fit.fit_mode = EIDOS_FIT_MODE_PAGE;
        p_article.fit.min_slot_entropy = 0.0f;
        p_article.fit.enable_multipage_exalg_trinity = true;
        p_article.fit.enable_cetd_boilerplate_removal = true;
        p_article.distill.top_k_containers = 2;
        p_article.distill.enable_cetd_boilerplate_removal = true;

        PresetSpec p_full_page{};
        p_full_page.name = "full-page";
        p_full_page.description = "Iterative full-page refinement preserving <head>/<meta> and repeating regions";
        p_full_page.summary_commands = "fit, run, export-selectors";
        p_full_page.fit.top_k_regions = 8;
        p_full_page.fit.enable_iterative_full_page = true;
        p_full_page.fit.enable_multipage_exalg_trinity = true;

        PresetSpec p_resilient{};
        p_resilient.name = "resilient";
        p_resilient.description = "Drift-hardened matching with robust locators, bipartite slot matching, and CSS canonicalization";
        p_resilient.summary_commands = "fit, run, extract, distill, export-selectors, inspect";
        p_resilient.fit.similarity_threshold = 0.55f;
        p_resilient.fit.simhash_max_hamming = 16;
        p_resilient.fit.enable_unordered_sibling_alignment = true;
        p_resilient.fit.enable_robust_locators = true;
        p_resilient.fit.enable_bipartite_slot_matching = true;
        p_resilient.extract.bipartite_slot_matching = true;
        p_resilient.extract.max_simhash_hamming = 16;
        p_resilient.css_canonicalize = true;

        PresetSpec p_strict{};
        p_strict.name = "strict";
        p_strict.description = "High-precision CI/Exam Gate enforcement with tight fill-rate and drift thresholds";
        p_strict.summary_commands = "fit, run, extract, export-selectors";
        p_strict.fit.similarity_threshold = 0.75f;
        p_strict.fit.simhash_max_hamming = 8;
        p_strict.extract.strict = true;
        p_strict.extract.min_required_fill_rate = 0.95f;
        p_strict.extract.min_type_conformance = 0.90f;
        p_strict.extract.max_simhash_hamming = 8;
        p_strict.extract.max_cardinality_drop_ratio = 0.25f;
        p_strict.context_sets = kStrictContextSets;

        PresetSpec p_minimal{};
        p_minimal.name = "minimal";
        p_minimal.description = "Fast, lightweight baseline with minimal optional passes and compact distill budgets";
        p_minimal.summary_commands = "fit, run, distill, export-selectors";
        p_minimal.fit.enable_minhash_lsh = false;
        p_minimal.fit.enable_weighted_stm = false;
        p_minimal.fit.enable_context_propagation = false;
        p_minimal.distill.top_k_containers = 1;
        p_minimal.distill.max_instances_per_container = 1;
        p_minimal.distill.max_text_chars = 80;
        p_minimal.distill.max_output_bytes = 4096;

        PresetSpec p_research{};
        p_research.name = "research";
        p_research.description = "Experimental/advanced algorithm suite (SA-IS, HDBSCAN, AP-TED, disjunctive, EXALG, CETD)";
        p_research.summary_commands = "fit, run, extract, distill, export-selectors";
        p_research.fit.enable_apted_alignment = true;
        p_research.fit.enable_disjunctive_schemas = true;
        p_research.fit.enable_unordered_sibling_alignment = true;
        p_research.fit.enable_robust_locators = true;
        p_research.fit.enable_bipartite_slot_matching = true;
        p_research.fit.enable_sais_suffix_array = true;
        p_research.fit.enable_hdbscan_clustering = true;
        p_research.fit.enable_multipage_exalg_trinity = true;
        p_research.fit.enable_cetd_boilerplate_removal = true;
        p_research.extract.bipartite_slot_matching = true;
        p_research.distill.enable_cetd_boilerplate_removal = true;

        return std::array<PresetSpec, 8>{
            p_default, p_catalog, p_article, p_full_page,
            p_resilient, p_strict, p_minimal, p_research
        };
    }();
    return kPresets;
}

inline const PresetSpec *find_preset(std::string_view name) {
    for (const auto &p : all_presets()) {
        if (p.name == name) return &p;
    }
    return nullptr;
}

inline std::string_view fit_mode_name(eidos_fit_mode_t m) {
    switch (m) {
        case EIDOS_FIT_MODE_AUTO:   return "auto";
        case EIDOS_FIT_MODE_LIST:   return "list";
        case EIDOS_FIT_MODE_PAGE:   return "page";
        case EIDOS_FIT_MODE_HYBRID: return "hybrid";
    }
    return "auto";
}

inline void print_unknown_preset_error(std::string_view name) {
    std::cerr << "Error: unknown preset '" << name << "'\n";
    static constexpr std::array<std::string_view, 8> kNames = {
        "default", "catalog", "article", "full-page", "resilient", "strict", "minimal", "research"
    };
    const std::string_view hint = suggest_closest(name, kNames, 3);
    if (!hint.empty()) {
        std::cerr << "Did you mean '" << hint << "'?\n";
    }
    std::cerr << "Run 'eidos presets' to list available built-in presets.\n";
}

// Pre-scan argv (stopping at "--") for --preset <name> / --preset=<name> so the preset
// is always applied as the base before explicit CLI flags regardless of argument order.
// Returns: 0 = not found, 1 = found and resolved (out points to static PresetSpec), -1 = error.
inline int prescan_preset_arg(int argc, char **argv, int start_idx, const PresetSpec *&out) {
    out = nullptr;
    std::string chosen;
    for (int i = start_idx; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (raw == "--") break;
        const ParsedFlag pf = split_flag_eq(raw);
        if (pf.name == "--preset") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return -1;
            chosen = std::string(val);
        }
    }
    if (chosen.empty()) return 0;
    const PresetSpec *p = find_preset(chosen);
    if (!p) {
        print_unknown_preset_error(chosen);
        return -1;
    }
    out = p;
    return 1;
}

// Consumes --preset <name> / --preset=<name> during the regular parse loop (already applied).
inline int try_skip_preset_flag(int &i, int argc, char **argv) {
    const ParsedFlag pf = split_flag_eq(argv[i]);
    if (pf.name != "--preset") return 0;
    std::string_view val;
    if (!take_flag_value(i, argc, argv, pf, val)) return -1;
    return 1;
}

inline void apply_preset_to_fit(const PresetSpec &p, eidos_config_t &cfg) {
    const auto &f = p.fit;
    if (f.fit_mode) cfg.fit_mode = *f.fit_mode;
    if (f.top_k_regions) cfg.top_k_regions = *f.top_k_regions;
    if (f.similarity_threshold) cfg.similarity_threshold = *f.similarity_threshold;
    if (f.simhash_max_hamming) cfg.simhash_max_hamming = *f.simhash_max_hamming;
    if (f.min_slot_entropy) cfg.min_slot_entropy = *f.min_slot_entropy;
    if (f.ignore_hashed_classes) cfg.ignore_hashed_classes = *f.ignore_hashed_classes;
    if (f.keep_all_attrs) cfg.keep_all_attrs = *f.keep_all_attrs;
    if (f.enable_iterative_full_page) cfg.enable_iterative_full_page = *f.enable_iterative_full_page;
    if (f.enable_minhash_lsh) cfg.enable_minhash_lsh = *f.enable_minhash_lsh;
    if (f.enable_weighted_stm) cfg.enable_weighted_stm = *f.enable_weighted_stm;
    if (f.enable_context_propagation) cfg.enable_context_propagation = *f.enable_context_propagation;
    if (f.enable_apted_alignment) cfg.enable_apted_alignment = *f.enable_apted_alignment;
    if (f.enable_disjunctive_schemas) cfg.enable_disjunctive_schemas = *f.enable_disjunctive_schemas;
    if (f.enable_unordered_sibling_alignment) cfg.enable_unordered_sibling_alignment = *f.enable_unordered_sibling_alignment;
    if (f.enable_robust_locators) cfg.enable_robust_locators = *f.enable_robust_locators;
    if (f.enable_bipartite_slot_matching) cfg.enable_bipartite_slot_matching = *f.enable_bipartite_slot_matching;
    if (f.enable_sais_suffix_array) cfg.enable_sais_suffix_array = *f.enable_sais_suffix_array;
    if (f.enable_hdbscan_clustering) cfg.enable_hdbscan_clustering = *f.enable_hdbscan_clustering;
    if (f.enable_multipage_exalg_trinity) cfg.enable_multipage_exalg_trinity = *f.enable_multipage_exalg_trinity;
    if (f.enable_cetd_boilerplate_removal) cfg.enable_cetd_boilerplate_removal = *f.enable_cetd_boilerplate_removal;
}

inline void apply_preset_to_extract(
    const PresetSpec &p,
    bool &strict,
    bool &diagnostics,
    bool &normalize_values,
    bool &bipartite_slot_matching,
    eidos_diag_config_t &diag_cfg) {
    const auto &e = p.extract;
    if (e.strict) strict = *e.strict;
    if (e.diagnostics) diagnostics = *e.diagnostics;
    if (e.normalize_values) normalize_values = *e.normalize_values;
    if (e.bipartite_slot_matching) bipartite_slot_matching = *e.bipartite_slot_matching;
    if (e.min_required_fill_rate) diag_cfg.min_required_fill_rate = *e.min_required_fill_rate;
    if (e.min_type_conformance) diag_cfg.min_type_conformance = *e.min_type_conformance;
    if (e.max_simhash_hamming) diag_cfg.max_simhash_hamming = *e.max_simhash_hamming;
    if (e.min_record_count) diag_cfg.min_record_count = *e.min_record_count;
    if (e.max_cardinality_drop_ratio) diag_cfg.max_cardinality_drop_ratio = *e.max_cardinality_drop_ratio;
}

inline void apply_preset_to_distill(const PresetSpec &p, eidos_distill_config_t &cfg) {
    const auto &d = p.distill;
    if (d.top_k_containers) cfg.top_k_containers = *d.top_k_containers;
    if (d.max_instances_per_container) cfg.max_instances_per_container = *d.max_instances_per_container;
    if (d.max_text_chars) cfg.max_text_chars = *d.max_text_chars;
    if (d.max_output_bytes) cfg.max_output_bytes = *d.max_output_bytes;
    if (d.ignore_hashed_classes) cfg.ignore_hashed_classes = *d.ignore_hashed_classes;
    if (d.enable_cetd_boilerplate_removal) cfg.enable_cetd_boilerplate_removal = *d.enable_cetd_boilerplate_removal;
}

inline void apply_preset_context(const PresetSpec &p, CliContextOptions &ctx_opt) {
    for (std::string_view kv : p.context_sets) {
        const size_t eq = kv.find('=');
        if (eq == std::string_view::npos || eq == 0) continue;
        ctx_opt.ops.push_back({
            ContextOpKind::SetKeyVal,
            std::string(kv.substr(0, eq)),
            std::string(kv.substr(eq + 1))
        });
    }
}

inline void apply_preset_css(const PresetSpec &p, CliCssOptions &css_opt) {
    if (!p.css_canonicalize) return;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    css_opt.enabled = true;
#else
    std::cerr << "Note: preset '" << p.name
              << "' enables CSS canonicalization, which is unavailable in non-Lexbor builds; skipping.\n";
#endif
}

inline std::vector<std::string> preset_fit_flags(const PresetSpec &p) {
    std::vector<std::string> out;
    const auto &f = p.fit;
    if (f.fit_mode) out.push_back("--mode " + std::string(fit_mode_name(*f.fit_mode)));
    if (f.top_k_regions) out.push_back("--top-k " + std::to_string(*f.top_k_regions));
    if (f.similarity_threshold) {
        std::ostringstream oss;
        oss << *f.similarity_threshold;
        out.push_back("--similarity " + oss.str());
    }
    if (f.simhash_max_hamming) out.push_back("--simhash-hamming " + std::to_string(*f.simhash_max_hamming));
    if (f.min_slot_entropy) {
        std::ostringstream oss;
        oss << *f.min_slot_entropy;
        out.push_back("--min-entropy " + oss.str());
    }
    if (f.ignore_hashed_classes && !*f.ignore_hashed_classes) out.emplace_back("--keep-hashed-classes");
    if (f.keep_all_attrs && *f.keep_all_attrs) out.emplace_back("--keep-all-attrs");
    if (f.enable_iterative_full_page && *f.enable_iterative_full_page) out.emplace_back("--iterative-full-page");
    if (f.enable_minhash_lsh && !*f.enable_minhash_lsh) out.emplace_back("--no-minhash-lsh");
    if (f.enable_weighted_stm && !*f.enable_weighted_stm) out.emplace_back("--no-weighted-stm");
    if (f.enable_context_propagation && !*f.enable_context_propagation) out.emplace_back("--no-context-propagation");
    if (f.enable_apted_alignment && *f.enable_apted_alignment) out.emplace_back("--apted");
    if (f.enable_disjunctive_schemas && *f.enable_disjunctive_schemas) out.emplace_back("--disjunctive");
    if (f.enable_unordered_sibling_alignment && *f.enable_unordered_sibling_alignment) out.emplace_back("--unordered-siblings");
    if (f.enable_robust_locators && *f.enable_robust_locators) out.emplace_back("--robust-locators");
    if (f.enable_bipartite_slot_matching && *f.enable_bipartite_slot_matching) out.emplace_back("--bipartite-slot-matching");
    if (f.enable_sais_suffix_array && *f.enable_sais_suffix_array) out.emplace_back("--sais");
    if (f.enable_hdbscan_clustering && *f.enable_hdbscan_clustering) out.emplace_back("--hdbscan");
    if (f.enable_multipage_exalg_trinity && *f.enable_multipage_exalg_trinity) out.emplace_back("--exalg-trinity");
    if (f.enable_cetd_boilerplate_removal && *f.enable_cetd_boilerplate_removal) out.emplace_back("--cetd");
    for (std::string_view kv : p.context_sets) {
        out.push_back("--context-set " + std::string(kv));
    }
    if (p.css_canonicalize) out.emplace_back("--css-canonicalize");
    return out;
}

inline std::vector<std::string> preset_extract_flags(const PresetSpec &p) {
    std::vector<std::string> out;
    const auto &e = p.extract;
    if (e.strict && *e.strict) out.emplace_back("--strict");
    if (e.diagnostics && *e.diagnostics) out.emplace_back("--diagnostics");
    if (e.normalize_values && *e.normalize_values) out.emplace_back("--normalize");
    if (e.bipartite_slot_matching && *e.bipartite_slot_matching) out.emplace_back("--bipartite-slot-matching");
    if (e.min_required_fill_rate) {
        std::ostringstream oss;
        oss << *e.min_required_fill_rate;
        out.push_back("--min-fill-rate " + oss.str());
    }
    if (e.min_type_conformance) {
        std::ostringstream oss;
        oss << *e.min_type_conformance;
        out.push_back("--min-type-conformance " + oss.str());
    }
    if (e.max_simhash_hamming) out.push_back("--max-simhash-hamming " + std::to_string(*e.max_simhash_hamming));
    if (e.min_record_count) out.push_back("--min-records " + std::to_string(*e.min_record_count));
    if (e.max_cardinality_drop_ratio) {
        std::ostringstream oss;
        oss << *e.max_cardinality_drop_ratio;
        out.push_back("--max-cardinality-drop " + oss.str());
    }
    if (p.css_canonicalize) out.emplace_back("--css-canonicalize");
    return out;
}

inline std::vector<std::string> preset_distill_flags(const PresetSpec &p) {
    std::vector<std::string> out;
    const auto &d = p.distill;
    if (d.top_k_containers) out.push_back("--top-k " + std::to_string(*d.top_k_containers));
    if (d.max_instances_per_container) out.push_back("--max-instances " + std::to_string(*d.max_instances_per_container));
    if (d.max_text_chars) out.push_back("--max-text " + std::to_string(*d.max_text_chars));
    if (d.max_output_bytes) out.push_back("--max-bytes " + std::to_string(*d.max_output_bytes));
    if (d.ignore_hashed_classes && !*d.ignore_hashed_classes) out.emplace_back("--keep-hashed-classes");
    if (d.enable_cetd_boilerplate_removal && *d.enable_cetd_boilerplate_removal) out.emplace_back("--cetd");
    for (std::string_view kv : p.context_sets) {
        out.push_back("--context-set " + std::string(kv));
    }
    if (p.css_canonicalize) out.emplace_back("--css-canonicalize");
    return out;
}

inline std::string format_preset_json(const PresetSpec &p) {
    std::ostringstream oss;
    auto write_opt_bool = [&](const char *key, const std::optional<bool> &v, bool &first) {
        if (!v) return;
        if (!first) oss << ",";
        first = false;
        oss << "\"" << key << "\":" << (*v ? "true" : "false");
    };
    auto write_opt_num = [&](const char *key, const auto &v, bool &first) {
        if (!v) return;
        if (!first) oss << ",";
        first = false;
        oss << "\"" << key << "\":" << *v;
    };

    oss << "{\"name\":" << json_escape_string(p.name)
        << ",\"description\":" << json_escape_string(p.description)
        << ",\"commands\":" << json_escape_string(p.summary_commands);

    oss << ",\"fit\":{";
    {
        bool first = true;
        if (p.fit.fit_mode) {
            oss << "\"mode\":" << json_escape_string(fit_mode_name(*p.fit.fit_mode));
            first = false;
        }
        write_opt_num("top_k", p.fit.top_k_regions, first);
        write_opt_num("similarity_threshold", p.fit.similarity_threshold, first);
        write_opt_num("simhash_max_hamming", p.fit.simhash_max_hamming, first);
        write_opt_num("min_slot_entropy", p.fit.min_slot_entropy, first);
        write_opt_bool("ignore_hashed_classes", p.fit.ignore_hashed_classes, first);
        write_opt_bool("keep_all_attrs", p.fit.keep_all_attrs, first);
        write_opt_bool("iterative_full_page", p.fit.enable_iterative_full_page, first);
        write_opt_bool("minhash_lsh", p.fit.enable_minhash_lsh, first);
        write_opt_bool("weighted_stm", p.fit.enable_weighted_stm, first);
        write_opt_bool("context_propagation", p.fit.enable_context_propagation, first);
        write_opt_bool("apted", p.fit.enable_apted_alignment, first);
        write_opt_bool("disjunctive", p.fit.enable_disjunctive_schemas, first);
        write_opt_bool("unordered_siblings", p.fit.enable_unordered_sibling_alignment, first);
        write_opt_bool("robust_locators", p.fit.enable_robust_locators, first);
        write_opt_bool("bipartite_slot_matching", p.fit.enable_bipartite_slot_matching, first);
        write_opt_bool("sais", p.fit.enable_sais_suffix_array, first);
        write_opt_bool("hdbscan", p.fit.enable_hdbscan_clustering, first);
        write_opt_bool("exalg_trinity", p.fit.enable_multipage_exalg_trinity, first);
        write_opt_bool("cetd", p.fit.enable_cetd_boilerplate_removal, first);
    }
    oss << "},\"extract\":{";
    {
        bool first = true;
        write_opt_bool("strict", p.extract.strict, first);
        write_opt_bool("diagnostics", p.extract.diagnostics, first);
        write_opt_bool("normalize", p.extract.normalize_values, first);
        write_opt_bool("bipartite_slot_matching", p.extract.bipartite_slot_matching, first);
        write_opt_num("min_fill_rate", p.extract.min_required_fill_rate, first);
        write_opt_num("min_type_conformance", p.extract.min_type_conformance, first);
        write_opt_num("max_simhash_hamming", p.extract.max_simhash_hamming, first);
        write_opt_num("min_records", p.extract.min_record_count, first);
        write_opt_num("max_cardinality_drop", p.extract.max_cardinality_drop_ratio, first);
    }
    oss << "},\"distill\":{";
    {
        bool first = true;
        write_opt_num("top_k_containers", p.distill.top_k_containers, first);
        write_opt_num("max_instances", p.distill.max_instances_per_container, first);
        write_opt_num("max_text_chars", p.distill.max_text_chars, first);
        write_opt_num("max_output_bytes", p.distill.max_output_bytes, first);
        write_opt_bool("ignore_hashed_classes", p.distill.ignore_hashed_classes, first);
        write_opt_bool("cetd", p.distill.enable_cetd_boilerplate_removal, first);
    }
    oss << "},\"context\":[";
    for (size_t i = 0; i < p.context_sets.size(); ++i) {
        if (i > 0) oss << ",";
        oss << json_escape_string(p.context_sets[i]);
    }
    oss << "],\"css_canonicalize\":" << (p.css_canonicalize ? "true" : "false") << "}";
    return oss.str();
}

} // namespace eidos_cli
