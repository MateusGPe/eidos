#pragma once

#include "cli_help.hpp"
#include "cli_io.hpp"
#include "cli_options.hpp"
#include "cli_presets.hpp"
#include "eidos.h"

#include <array>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace eidos_cli {

struct FitParseState {
    eidos_config_t cfg = eidos_default_config();
    CliContextOptions ctx_opt;
    CliCssOptions css_opt;
    std::vector<std::string> seed_storage;
    std::map<std::string, std::vector<std::string>> labeled_seed_map;
    std::vector<const char *> seed_ptrs;
    std::vector<std::vector<const char *>> labeled_val_ptrs;
    std::vector<eidos_labeled_seed_t> labeled_structs;
    UniqueContext ctx;

    bool finalize_config() {
        seed_ptrs.clear();
        seed_ptrs.reserve(seed_storage.size());
        for (const auto &s : seed_storage) seed_ptrs.push_back(s.c_str());
        cfg.wanted_seeds = seed_ptrs.empty() ? nullptr : seed_ptrs.data();
        cfg.wanted_seeds_count = seed_ptrs.size();

        labeled_val_ptrs.clear();
        labeled_structs.clear();
        labeled_val_ptrs.reserve(labeled_seed_map.size());
        labeled_structs.reserve(labeled_seed_map.size());
        for (const auto &[sname, vals] : labeled_seed_map) {
            std::vector<const char *> vptrs;
            vptrs.reserve(vals.size());
            for (const auto &v : vals) vptrs.push_back(v.c_str());
            labeled_val_ptrs.push_back(std::move(vptrs));
            eidos_labeled_seed_t ls{};
            ls.slot_name = sname.c_str();
            ls.values = labeled_val_ptrs.back().data();
            ls.values_count = labeled_val_ptrs.back().size();
            labeled_structs.push_back(ls);
        }
        cfg.labeled_seeds = labeled_structs.empty() ? nullptr : labeled_structs.data();
        cfg.labeled_seeds_count = labeled_structs.size();

        if (!ctx_opt.empty()) {
            ctx = build_cli_context(ctx_opt);
            if (!ctx) return false;
            cfg.context = ctx.get();
        }
        if (css_opt.enabled) {
#ifndef EIDOS_HAS_CSS_SIGNATURES
            std::cerr << "Error: CSS canonicalization requires Lexbor backend\n";
            return false;
#else
            if (!load_cli_css_options(css_opt)) return false;
            cfg.enable_css_canonicalization = true;
            cfg.css_buffers = css_opt.css_ptrs.empty() ? nullptr : css_opt.css_ptrs.data();
            cfg.css_lens = css_opt.css_lens.empty() ? nullptr : css_opt.css_lens.data();
            cfg.css_buffers_count = css_opt.css_ptrs.size();
            cfg.css_store = css_opt.store.get();
            cfg.css_config = &css_opt.css_cfg;
#endif
        }
        return true;
    }
};

// Returns: 0 = not a fit flag, 1 = consumed, -1 = error
inline int try_parse_fit_flag(int &i, int argc, char **argv, FitParseState &st) {
    const ParsedFlag pf = split_flag_eq(argv[i]);
    const std::string_view arg = pf.name;

    if (arg == "--seed") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        st.seed_storage.emplace_back(val);
        return 1;
    }
    if (arg == "--labeled-seed") {
        std::string_view kv;
        if (!take_flag_value(i, argc, argv, pf, kv)) return -1;
        const size_t eq = kv.find('=');
        if (eq == std::string_view::npos || eq == 0 || eq + 1 >= kv.size()) {
            std::cerr << "Error: --labeled-seed must be formatted as slot_name=value\n";
            return -1;
        }
        st.labeled_seed_map[std::string(kv.substr(0, eq))].emplace_back(kv.substr(eq + 1));
        return 1;
    }
    if (arg == "--similarity") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        float v = 0.0f;
        if (!parse_strict_float(std::string(val).c_str(), v) || v < 0.0f || v > 1.0f) {
            std::cerr << "Error: invalid float in [0.0, 1.0] for --similarity\n";
            return -1;
        }
        st.cfg.similarity_threshold = v;
        return 1;
    }
    if (arg == "--simhash-hamming") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        uint32_t v = 0;
        if (!parse_strict_uint32(std::string(val).c_str(), v) || v > 64) {
            std::cerr << "Error: invalid integer in [0, 64] for --simhash-hamming\n";
            return -1;
        }
        st.cfg.simhash_max_hamming = static_cast<uint8_t>(v);
        return 1;
    }
    if (arg == "--min-entropy") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        float v = 0.0f;
        if (!parse_strict_float(std::string(val).c_str(), v) || v < 0.0f || v > 1.0f) {
            std::cerr << "Error: invalid float in [0.0, 1.0] for --min-entropy\n";
            return -1;
        }
        st.cfg.min_slot_entropy = v;
        return 1;
    }
    if (arg == "--mode") {
        std::string_view m;
        if (!take_flag_value(i, argc, argv, pf, m)) return -1;
        if (m == "auto") st.cfg.fit_mode = EIDOS_FIT_MODE_AUTO;
        else if (m == "list") st.cfg.fit_mode = EIDOS_FIT_MODE_LIST;
        else if (m == "page") st.cfg.fit_mode = EIDOS_FIT_MODE_PAGE;
        else if (m == "hybrid") st.cfg.fit_mode = EIDOS_FIT_MODE_HYBRID;
        else {
            std::cerr << "Error: invalid --mode '" << m << "' (expected auto|list|page|hybrid)\n";
            return -1;
        }
        return 1;
    }
    if (arg == "--top-k") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        uint32_t v = 0;
        if (!parse_strict_uint32(std::string(val).c_str(), v)) {
            std::cerr << "Error: invalid unsigned integer for --top-k\n";
            return -1;
        }
        st.cfg.top_k_regions = (v == 0) ? 1 : v;
        return 1;
    }
    if (arg == "--apted-max-nodes") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        uint32_t v = 0;
        if (!parse_strict_uint32(std::string(val).c_str(), v)) {
            std::cerr << "Error: invalid unsigned integer for --apted-max-nodes\n";
            return -1;
        }
        st.cfg.apted_max_nodes = v;
        return 1;
    }
    if (!pf.has_inline_val) {
        if (arg == "--keep-hashed-classes") { st.cfg.ignore_hashed_classes = false; return 1; }
        if (arg == "--all-regions") { st.cfg.top_k_regions = 16; return 1; }
        if (arg == "--iterative-full-page" || arg == "--full-page-refine") {
            st.cfg.enable_iterative_full_page = true;
            return 1;
        }
        if (arg == "--keep-all-attrs") { st.cfg.keep_all_attrs = true; return 1; }
        if (arg == "--no-wrapper-contraction") { st.cfg.enable_wrapper_contraction = false; return 1; }
        if (arg == "--no-dbscan") { st.cfg.enable_dbscan_clustering = false; return 1; }
        if (arg == "--no-token-lcs") { st.cfg.enable_token_lcs = false; return 1; }
        if (arg == "--no-pta") { st.cfg.enable_partial_tree_alignment = false; return 1; }
        if (arg == "--no-minhash-lsh") { st.cfg.enable_minhash_lsh = false; return 1; }
        if (arg == "--no-weighted-stm") { st.cfg.enable_weighted_stm = false; return 1; }
        if (arg == "--no-landmark-anchoring") { st.cfg.enable_landmark_anchoring = false; return 1; }
        if (arg == "--no-context-propagation") { st.cfg.enable_context_propagation = false; return 1; }
        if (arg == "--no-dedup-mirror-attrs") { st.cfg.deduplicate_text_mirror_attrs = false; return 1; }
        if (arg == "--apted") { st.cfg.enable_apted_alignment = true; return 1; }
        if (arg == "--disjunctive") { st.cfg.enable_disjunctive_schemas = true; return 1; }
        if (arg == "--unordered-siblings") { st.cfg.enable_unordered_sibling_alignment = true; return 1; }
        if (arg == "--robust-locators") { st.cfg.enable_robust_locators = true; return 1; }
        if (arg == "--bipartite-slot-matching") { st.cfg.enable_bipartite_slot_matching = true; return 1; }
        if (arg == "--sais") { st.cfg.enable_sais_suffix_array = true; return 1; }
        if (arg == "--hdbscan") { st.cfg.enable_hdbscan_clustering = true; return 1; }
        if (arg == "--exalg-trinity") { st.cfg.enable_multipage_exalg_trinity = true; return 1; }
        if (arg == "--cetd") { st.cfg.enable_cetd_boilerplate_removal = true; return 1; }
    }
    if (int ctx_rc = try_parse_context_flag(i, argc, argv, st.ctx_opt); ctx_rc != 0) return ctx_rc;
    if (int css_rc = try_parse_css_flag(i, argc, argv, st.css_opt); css_rc != 0) return css_rc;
    return 0;
}

inline int cmd_fit(int argc, char **argv) {
    FitParseState st;
    std::string out_path;
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    bool quiet = false;
    bool verbose = false;
    bool after_dd = false;
    std::vector<std::string> html_files;

    static constexpr std::array<std::string_view, 19> kFitFlags = {
        "-o", "--output", "--preset", "--seed", "--labeled-seed", "--similarity", "--simhash-hamming",
        "--min-entropy", "--keep-hashed-classes", "--mode", "--top-k", "--all-regions",
        "--iterative-full-page", "--keep-all-attrs", "--pretty", "--compact", "-q", "--quiet", "-v"
    };

    const PresetSpec *preset = nullptr;
    if (int prc = prescan_preset_arg(argc, argv, 2, preset); prc < 0) {
        return 1;
    } else if (prc > 0 && preset) {
        apply_preset_to_fit(*preset, st.cfg);
        apply_preset_context(*preset, st.ctx_opt);
        apply_preset_css(*preset, st.css_opt);
    }

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") {
            after_dd = true;
            continue;
        }
        if (after_dd || !raw.starts_with("-") || raw == "-") {
            html_files.emplace_back(raw);
            continue;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (int prc = try_skip_preset_flag(i, argc, argv); prc != 0) {
            if (prc < 0) return 1;
        } else if (arg == "-o" || arg == "--output") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "--pretty" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Pretty;
        } else if (arg == "--compact" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Compact;
        } else if ((arg == "-q" || arg == "--quiet") && !pf.has_inline_val) {
            quiet = true;
        } else if ((arg == "-v" || arg == "--verbose") && !pf.has_inline_val) {
            verbose = true;
        } else if (arg == "-h" || arg == "--help") {
            print_help_fit(false);
            return 0;
        } else if (arg == "--help-all") {
            print_help_fit(true);
            return 0;
        } else if (int frc = try_parse_fit_flag(i, argc, argv, st); frc != 0) {
            if (frc < 0) return 1;
        } else {
            print_unknown_option_error(raw, kFitFlags, "fit");
            return 1;
        }
    }

    std::vector<std::string> contents;
    if (!read_html_inputs_or_stdin(html_files, contents, "fit")) return 1;

    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(contents.size());
    lens.reserve(contents.size());
    for (const auto &s : contents) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }

    if (!st.finalize_config()) return 1;

    UniqueModel model(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &st.cfg));
    if (!model) {
        std::cerr << "Error: failed to induce schema from provided HTML document(s)\n";
        return 1;
    }

    UniqueCString rules(eidos_save_rules_json(model.get()));
    if (!rules) {
        std::cerr << "Error: failed to serialize induced model\n";
        return 1;
    }
    const std::string rendered = resolve_pretty(pretty_mode, out_path)
        ? pretty_print_json(rules.get())
        : std::string(rules.get());
    if (write_output_or_stdout(out_path, rendered) != 0) return 1;
    if (verbose && !quiet) {
        std::cerr << "[eidos fit] Induced model from " << html_files.size()
                  << " input(s) -> " << (out_path.empty() ? "stdout" : out_path) << "\n";
    }
    return 0;
}

} // namespace eidos_cli
