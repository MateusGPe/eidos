#include "cli_completions.hpp"
#include "cli_format.hpp"
#include "cli_help.hpp"
#include "cli_options.hpp"
#include "cli_term.hpp"
#include "eidos.h"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.h"
#include "eidos_css.hpp"
#endif

#include <array>
#include <iostream>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace eidos_cli;

enum class JsonPrettyMode {
    Auto,
    Pretty,
    Compact
};

bool resolve_pretty(JsonPrettyMode mode, const std::string &out_path) noexcept {
    if (mode == JsonPrettyMode::Pretty) return true;
    if (mode == JsonPrettyMode::Compact) return false;
    return out_path.empty() && stdout_is_tty();
}

int write_output_or_stdout(
    const std::string &out_path,
    std::string_view content,
    bool trailing_newline = true) {
    if (out_path.empty()) {
        std::cout << content;
        if (trailing_newline && (content.empty() || content.back() != '\n')) {
            std::cout << "\n";
        }
        return 0;
    }
    std::string buf(content);
    if (trailing_newline && (buf.empty() || buf.back() != '\n')) {
        buf.push_back('\n');
    }
    if (!write_file_bytes(out_path, buf)) {
        std::cerr << "Error: failed to write output to '" << out_path << "'\n";
        return 1;
    }
    return 0;
}

UniqueModel load_model_from_file(const std::string &model_path) {
    std::string rules;
    if (!read_file_bytes(model_path, rules)) {
        std::cerr << "Error: cannot read model file '" << model_path << "'\n";
        return nullptr;
    }
    UniqueModel model(eidos_load_rules_json(rules.data(), rules.size()));
    if (!model) {
        std::cerr << "Error: invalid rules JSON in '" << model_path << "'\n";
        return nullptr;
    }
    return model;
}

bool read_html_inputs_or_stdin(
    std::vector<std::string> &paths,
    std::vector<std::string> &contents,
    std::string_view cmd_name) {
    if (paths.empty()) {
        if (!stdin_is_tty()) {
            paths.emplace_back("-");
        } else {
            std::cerr << "Error: '" << cmd_name
                      << "' requires at least one HTML file (or '-' / piped stdin)\n";
            return false;
        }
    }
    contents.clear();
    contents.reserve(paths.size());
    for (const auto &path : paths) {
        std::string buf;
        if (!read_file_bytes(path, buf)) {
            std::cerr << "Error: cannot read HTML file '" << path << "'\n";
            return false;
        }
        contents.push_back(std::move(buf));
    }
    return true;
}

bool read_single_html_or_stdin(
    std::string &path,
    std::string &content,
    std::string_view cmd_name) {
    if (path.empty()) {
        if (!stdin_is_tty()) {
            path = "-";
        } else {
            std::cerr << "Error: '" << cmd_name
                      << "' requires <html_file|-> (or piped stdin)\n";
            return false;
        }
    }
    if (!read_file_bytes(path, content)) {
        std::cerr << "Error: cannot read HTML file '" << path << "'\n";
        return false;
    }
    return true;
}

bool apply_css_to_extract_opts(CliCssOptions &css_opt, eidos_extract_options_t &ext_opts) {
    if (!css_opt.enabled) return true;
#ifndef EIDOS_HAS_CSS_SIGNATURES
    (void)ext_opts;
    std::cerr << "Error: CSS canonicalization requires Lexbor backend\n";
    return false;
#else
    if (!load_cli_css_options(css_opt)) return false;
    ext_opts.css_buffers = css_opt.css_ptrs.empty() ? nullptr : css_opt.css_ptrs.data();
    ext_opts.css_lens = css_opt.css_lens.empty() ? nullptr : css_opt.css_lens.data();
    ext_opts.css_buffers_count = css_opt.css_ptrs.size();
    ext_opts.css_store = css_opt.store.get();
    ext_opts.css_config = &css_opt.css_cfg;
    return true;
#endif
}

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
int try_parse_fit_flag(int &i, int argc, char **argv, FitParseState &st) {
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
    }
    if (int ctx_rc = try_parse_context_flag(i, argc, argv, st.ctx_opt); ctx_rc != 0) return ctx_rc;
    if (int css_rc = try_parse_css_flag(i, argc, argv, st.css_opt); css_rc != 0) return css_rc;
    return 0;
}

int cmd_help(int argc, char **argv) {
    if (argc < 3) {
        print_usage();
        return 0;
    }
    const std::string_view topic = argv[2];
    if (topic == "fit") { print_help_fit(false); return 0; }
    if (topic == "run") { print_help_run(false); return 0; }
    if (topic == "extract") { print_help_extract(); return 0; }
    if (topic == "bind") { print_help_bind(); return 0; }
    if (topic == "distill") { print_help_distill(); return 0; }
    if (topic == "template") { print_help_template(); return 0; }
    if (topic == "export-xsel2") { print_help_export_xsel2(); return 0; }
    if (topic == "export-schema") { print_help_export_schema(); return 0; }
    if (topic == "inspect") { print_help_inspect(); return 0; }
    if (topic == "context") { print_help_context(); return 0; }
    if (topic == "completions") { print_help_completions(); return 0; }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    if (topic == "css") { print_help_css(); return 0; }
#endif
    if (topic == "-h" || topic == "--help" || topic == "help") {
        print_usage();
        return 0;
    }
    std::cerr << "Error: unknown help topic '" << topic << "'\n";
    static constexpr std::array<std::string_view, 13> kTopics = {
        "run", "fit", "extract", "bind", "distill", "template",
        "export-xsel2", "export-schema", "inspect", "context", "css", "completions", "help"
    };
    const std::string_view hint = suggest_closest(topic, kTopics, 3);
    if (!hint.empty()) {
        std::cerr << "Did you mean '" << hint << "'?\n";
    }
    std::cerr << "\n";
    print_usage();
    return 1;
}

int cmd_context(int argc, char **argv) {
    if (argc < 3) {
        std::cerr << "Error: 'eidos context' requires an action: 'defaults' or 'merge'\n";
        return 1;
    }
    const std::string_view action = argv[2];
    if (action == "-h" || action == "--help") {
        print_help_context();
        return 0;
    }
    if (action != "defaults" && action != "merge") {
        std::cerr << "Error: unknown 'eidos context' action '" << action
                  << "' (expected 'defaults' or 'merge')\n";
        return 1;
    }

    std::string out_path;
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    CliContextOptions ctx_opt;
    for (int i = 3; i < argc; ++i) {
        const ParsedFlag pf = split_flag_eq(argv[i]);
        const std::string_view arg = pf.name;
        if (arg == "-o" || arg == "--output") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "--pretty" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Pretty;
        } else if (arg == "--compact" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Compact;
        } else if (arg == "-h" || arg == "--help") {
            print_help_context();
            return 0;
        } else if (action == "merge") {
            if (int ctx_rc = try_parse_context_flag(i, argc, argv, ctx_opt); ctx_rc != 0) {
                if (ctx_rc < 0) return 1;
                continue;
            }
            print_unknown_option_error(argv[i], {}, "context");
            return 1;
        } else {
            print_unknown_option_error(argv[i], {}, "context");
            return 1;
        }
    }

    UniqueContext ctx = build_cli_context(ctx_opt);
    if (!ctx) return 1;
    UniqueCString json(eidos_context_save_json(ctx.get()));
    if (!json) {
        std::cerr << "Error: failed to serialize RuntimeContext\n";
        return 1;
    }
    std::string rendered = resolve_pretty(pretty_mode, out_path)
        ? pretty_print_json(json.get())
        : std::string(json.get());
    return write_output_or_stdout(out_path, rendered);
}

int cmd_fit(int argc, char **argv) {
    FitParseState st;
    std::string out_path;
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    bool quiet = false;
    bool verbose = false;
    bool after_dd = false;
    std::vector<std::string> html_files;

    static constexpr std::array<std::string_view, 18> kFitFlags = {
        "-o", "--output", "--seed", "--labeled-seed", "--similarity", "--simhash-hamming",
        "--min-entropy", "--keep-hashed-classes", "--mode", "--top-k", "--all-regions",
        "--iterative-full-page", "--keep-all-attrs", "--pretty", "--compact", "-q", "--quiet", "-v"
    };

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
        if (arg == "-o" || arg == "--output") {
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

int run_extract_on_buffers(
    eidos_model_t *model,
    const std::vector<std::string> &names,
    const std::vector<std::string> &htmls,
    eidos_extract_options_t &ext_opts,
    bool diagnostics,
    bool strict,
    OutputFormat fmt,
    bool pretty,
    const std::string &out_path,
    bool quiet,
    bool verbose) {
    std::vector<ExtractionFileResult> results;
    results.reserve(htmls.size());
    bool any_unhealthy = false;

    for (size_t idx = 0; idx < htmls.size(); ++idx) {
        const std::string &html = htmls[idx];
        std::string payload;
        if (diagnostics || strict) {
            UniqueCString diag_out(eidos_extract_html_with_diag_options(
                model, html.data(), html.size(), &ext_opts));
            if (!diag_out) {
                std::cerr << "Error: extraction failed for '" << names[idx] << "'\n";
                return 1;
            }
            const std::string_view diag_sv(diag_out.get());
            if (diag_sv.find("\"diagnostics\":{\"healthy\":false") != std::string_view::npos) {
                any_unhealthy = true;
            }
            if (diagnostics) {
                payload = std::string(diag_sv);
            } else {
                UniqueCString rec_out(eidos_extract_html_with_options(
                    model, html.data(), html.size(), &ext_opts));
                if (!rec_out) {
                    std::cerr << "Error: extraction failed for '" << names[idx] << "'\n";
                    return 1;
                }
                payload = rec_out.get();
            }
        } else {
            UniqueCString json_out(eidos_extract_html_with_options(
                model, html.data(), html.size(), &ext_opts));
            if (!json_out) {
                std::cerr << "Error: extraction failed for '" << names[idx] << "'\n";
                return 1;
            }
            payload = json_out.get();
        }
        results.push_back({names[idx], std::move(payload)});
    }

    const std::string formatted = format_extraction_results(results, fmt, pretty);
    if (write_output_or_stdout(out_path, formatted) != 0) return 1;

    if (verbose && !quiet) {
        size_t total_records = 0;
        for (const auto &r : results) {
            total_records += detail::extract_records_from_json(r.raw_json).size();
        }
        std::cerr << "[eidos] Extracted " << total_records << " record(s) from "
                  << results.size() << " document(s)\n";
    }
    return any_unhealthy ? 2 : 0;
}

int cmd_extract(int argc, char **argv) {
    std::string model_path;
    std::string out_path;
    std::vector<std::string> html_files;
    bool diagnostics = false;
    bool strict = false;
    bool normalize_values = false;
    std::string base_url;
    OutputFormat fmt = OutputFormat::Json;
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    bool quiet = false;
    bool verbose = false;
    bool after_dd = false;
    eidos_diag_config_t diag_cfg = eidos_default_diag_config();
    CliCssOptions css_opt;

    static constexpr std::array<std::string_view, 16> kExtractFlags = {
        "-m", "--model", "-o", "--output", "--format", "--pretty", "--compact",
        "--normalize", "--base-url", "--diagnostics", "--strict", "-q", "--quiet",
        "-v", "--verbose", "--min-records"
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") {
            after_dd = true;
            continue;
        }
        if (after_dd || !raw.starts_with("-") || raw == "-") {
            if (model_path.empty() && raw != "-") {
                model_path = std::string(raw);
            } else {
                html_files.emplace_back(raw);
            }
            continue;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (arg == "--model" || arg == "-m") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            model_path = std::string(val);
        } else if (arg == "--output" || arg == "-o") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "--format") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            if (!parse_output_format(val, fmt)) {
                std::cerr << "Error: unknown format '" << val
                          << "' (expected json, jsonl, csv, or table)\n";
                return 1;
            }
        } else if (arg == "--pretty" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Pretty;
        } else if (arg == "--compact" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Compact;
        } else if (arg == "--diagnostics" && !pf.has_inline_val) {
            diagnostics = true;
        } else if (arg == "--strict" && !pf.has_inline_val) {
            strict = true;
        } else if (arg == "--normalize" && !pf.has_inline_val) {
            normalize_values = true;
        } else if (arg == "--base-url") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            base_url = std::string(val);
        } else if ((arg == "-q" || arg == "--quiet") && !pf.has_inline_val) {
            quiet = true;
        } else if ((arg == "-v" || arg == "--verbose") && !pf.has_inline_val) {
            verbose = true;
        } else if (int diag_rc = try_parse_diag_flag(i, argc, argv, diag_cfg); diag_rc != 0) {
            if (diag_rc < 0) return 1;
        } else if (int css_rc = try_parse_css_flag(i, argc, argv, css_opt); css_rc != 0) {
            if (css_rc < 0) return 1;
        } else if (arg == "-h" || arg == "--help") {
            print_help_extract();
            return 0;
        } else {
            print_unknown_option_error(raw, kExtractFlags, "extract");
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'extract' requires --model <rules.json> (or positional <rules.json>)\n";
        std::cerr << "Try 'eidos extract --help' for more information.\n";
        return 1;
    }

    std::vector<std::string> html_contents;
    if (!read_html_inputs_or_stdin(html_files, html_contents, "extract")) return 1;

    UniqueModel model = load_model_from_file(model_path);
    if (!model) return 1;

    eidos_extract_options_t ext_opts = eidos_default_extract_options();
    ext_opts.normalize_values = normalize_values;
    ext_opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
    if (diagnostics || strict) ext_opts.diag_cfg = &diag_cfg;
    if (!apply_css_to_extract_opts(css_opt, ext_opts)) return 1;

    return run_extract_on_buffers(
        model.get(), html_files, html_contents, ext_opts,
        diagnostics, strict, fmt, resolve_pretty(pretty_mode, out_path),
        out_path, quiet, verbose);
}

int cmd_run(int argc, char **argv) {
    FitParseState st;
    std::vector<std::string> train_files;
    std::vector<std::string> target_files;
    std::string save_model_path;
    std::string out_path;
    OutputFormat fmt = OutputFormat::Json;
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    bool normalize_values = false;
    std::string base_url;
    bool quiet = false;
    bool verbose = false;
    bool after_dd = false;

    static constexpr std::array<std::string_view, 14> kRunFlags = {
        "--on", "--save-model", "-o", "--output", "--format", "--pretty", "--compact",
        "--normalize", "--base-url", "--seed", "--labeled-seed", "--mode", "-q", "-v"
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") {
            after_dd = true;
            continue;
        }
        if (after_dd || !raw.starts_with("-") || raw == "-") {
            train_files.emplace_back(raw);
            continue;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (arg == "--on") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            target_files.emplace_back(val);
        } else if (arg == "--save-model") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            save_model_path = std::string(val);
        } else if (arg == "-o" || arg == "--output") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "--format") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            if (!parse_output_format(val, fmt)) {
                std::cerr << "Error: unknown format '" << val
                          << "' (expected json, jsonl, csv, or table)\n";
                return 1;
            }
        } else if (arg == "--pretty" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Pretty;
        } else if (arg == "--compact" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Compact;
        } else if (arg == "--normalize" && !pf.has_inline_val) {
            normalize_values = true;
        } else if (arg == "--base-url") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            base_url = std::string(val);
        } else if ((arg == "-q" || arg == "--quiet") && !pf.has_inline_val) {
            quiet = true;
        } else if ((arg == "-v" || arg == "--verbose") && !pf.has_inline_val) {
            verbose = true;
        } else if (arg == "-h" || arg == "--help") {
            print_help_run(false);
            return 0;
        } else if (arg == "--help-all") {
            print_help_run(true);
            return 0;
        } else if (int frc = try_parse_fit_flag(i, argc, argv, st); frc != 0) {
            if (frc < 0) return 1;
        } else {
            print_unknown_option_error(raw, kRunFlags, "run");
            return 1;
        }
    }

    std::vector<std::string> train_contents;
    if (!read_html_inputs_or_stdin(train_files, train_contents, "run")) return 1;

    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(train_contents.size());
    lens.reserve(train_contents.size());
    for (const auto &s : train_contents) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }

    if (!st.finalize_config()) return 1;

    UniqueModel model(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &st.cfg));
    if (!model) {
        std::cerr << "Error: failed to induce schema from provided HTML document(s)\n";
        return 1;
    }

    if (!save_model_path.empty()) {
        UniqueCString rules(eidos_save_rules_json(model.get()));
        if (!rules || !write_file_bytes(save_model_path, rules.get())) {
            std::cerr << "Error: failed to write saved model to '" << save_model_path << "'\n";
            return 1;
        }
    }

    std::vector<std::string> target_contents;
    if (target_files.empty()) {
        target_files = train_files;
        target_contents = std::move(train_contents);
    } else if (!read_html_inputs_or_stdin(target_files, target_contents, "run")) {
        return 1;
    }

    eidos_extract_options_t ext_opts = eidos_default_extract_options();
    ext_opts.normalize_values = normalize_values;
    ext_opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
    if (!apply_css_to_extract_opts(st.css_opt, ext_opts)) return 1;

    return run_extract_on_buffers(
        model.get(), target_files, target_contents, ext_opts,
        false, false, fmt, resolve_pretty(pretty_mode, out_path),
        out_path, quiet, verbose);
}

int cmd_distill(int argc, char **argv) {
    eidos_distill_config_t cfg = eidos_default_distill_config();
    std::string html_path;
    std::string out_path;
    CliContextOptions ctx_opt;
    CliCssOptions css_opt;
    bool after_dd = false;

    static constexpr std::array<std::string_view, 8> kDistillFlags = {
        "-o", "--output", "--format", "--top-k", "--max-instances",
        "--max-text", "--max-bytes", "--keep-hashed-classes"
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") { after_dd = true; continue; }
        if (after_dd || !raw.starts_with("-") || raw == "-") {
            html_path = std::string(raw);
            continue;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (arg == "-o" || arg == "--output") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "--format") {
            std::string_view fmt;
            if (!take_flag_value(i, argc, argv, pf, fmt)) return 1;
            if (fmt == "html") cfg.format = EIDOS_DISTILL_HTML;
            else if (fmt == "json") cfg.format = EIDOS_DISTILL_JSON;
            else if (fmt == "overlay-html") cfg.format = EIDOS_DISTILL_OVERLAY_HTML;
            else {
                std::cerr << "Error: unknown format '" << fmt
                          << "' (expected html, json, or overlay-html)\n";
                return 1;
            }
        } else if (arg == "--top-k") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            if (!parse_strict_uint32(std::string(val).c_str(), cfg.top_k_containers)) {
                std::cerr << "Error: invalid unsigned integer for --top-k\n";
                return 1;
            }
        } else if (arg == "--max-instances") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            if (!parse_strict_uint32(std::string(val).c_str(), cfg.max_instances_per_container)) {
                std::cerr << "Error: invalid unsigned integer for --max-instances\n";
                return 1;
            }
        } else if (arg == "--max-text") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            if (!parse_strict_uint32(std::string(val).c_str(), cfg.max_text_chars)) {
                std::cerr << "Error: invalid unsigned integer for --max-text\n";
                return 1;
            }
        } else if (arg == "--max-bytes") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            uint32_t v = 0;
            if (!parse_strict_uint32(std::string(val).c_str(), v)) {
                std::cerr << "Error: invalid unsigned integer for --max-bytes\n";
                return 1;
            }
            cfg.max_output_bytes = v;
        } else if (arg == "--keep-hashed-classes" && !pf.has_inline_val) {
            cfg.ignore_hashed_classes = false;
        } else if (int ctx_rc = try_parse_context_flag(i, argc, argv, ctx_opt); ctx_rc != 0) {
            if (ctx_rc < 0) return 1;
        } else if (int css_rc = try_parse_css_flag(i, argc, argv, css_opt); css_rc != 0) {
            if (css_rc < 0) return 1;
        } else if (arg == "-h" || arg == "--help") {
            print_help_distill();
            return 0;
        } else {
            print_unknown_option_error(raw, kDistillFlags, "distill");
            return 1;
        }
    }

    std::string html;
    if (!read_single_html_or_stdin(html_path, html, "distill")) return 1;

    UniqueContext ctx;
    if (!ctx_opt.empty()) {
        ctx = build_cli_context(ctx_opt);
        if (!ctx) return 1;
        cfg.context = ctx.get();
    }
    if (css_opt.enabled) {
#ifndef EIDOS_HAS_CSS_SIGNATURES
        std::cerr << "Error: CSS canonicalization requires Lexbor backend\n";
        return 1;
#else
        if (!load_cli_css_options(css_opt)) return 1;
        cfg.enable_css_canonicalization = true;
        cfg.css_buffers = css_opt.css_ptrs.empty() ? nullptr : css_opt.css_ptrs.data();
        cfg.css_lens = css_opt.css_lens.empty() ? nullptr : css_opt.css_lens.data();
        cfg.css_buffers_count = css_opt.css_ptrs.size();
        cfg.css_store = css_opt.store.get();
        cfg.css_config = &css_opt.css_cfg;
#endif
    }

    UniqueCString out(eidos_distill_html(html.data(), html.size(), &cfg));
    if (!out) {
        std::cerr << "Error: distillation failed\n";
        return 1;
    }
    return write_output_or_stdout(out_path, out.get());
}

int cmd_bind(int argc, char **argv) {
    std::string model_path;
    std::string map_arg;
    std::string out_path;
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    bool after_dd = false;
    static constexpr std::array<std::string_view, 7> kBindFlags = {
        "-m", "--model", "--map", "-o", "--output", "--pretty", "--compact"
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") { after_dd = true; continue; }
        if (after_dd || !raw.starts_with("-")) {
            if (model_path.empty()) {
                model_path = std::string(raw);
                continue;
            }
            std::cerr << "Error: unexpected positional argument '" << raw << "'\n";
            return 1;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (arg == "--model" || arg == "-m") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            model_path = std::string(val);
        } else if (arg == "--map") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            map_arg = std::string(val);
        } else if (arg == "--output" || arg == "-o") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "--pretty" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Pretty;
        } else if (arg == "--compact" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Compact;
        } else if (arg == "-h" || arg == "--help") {
            print_help_bind();
            return 0;
        } else {
            print_unknown_option_error(raw, kBindFlags, "bind");
            return 1;
        }
    }

    if (model_path.empty() || map_arg.empty()) {
        std::cerr << "Error: 'bind' requires --model <rules.json> and --map <file|json>\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) return 1;

    std::string map_json;
    if (!map_arg.empty() && map_arg.front() == '{') {
        map_json = map_arg;
    } else if (!read_file_bytes(map_arg, map_json)) {
        std::cerr << "Error: cannot read mapping file '" << map_arg << "'\n";
        return 1;
    }

    UniqueModel bound(eidos_bind_slots(model.get(), map_json.data(), map_json.size()));
    if (!bound) {
        std::cerr << "Error: invalid slot binding mapping\n";
        return 1;
    }
    UniqueCString rules(eidos_save_rules_json(bound.get()));
    if (!rules) {
        std::cerr << "Error: failed to serialize bound model\n";
        return 1;
    }
    const std::string rendered = resolve_pretty(pretty_mode, out_path)
        ? pretty_print_json(rules.get())
        : std::string(rules.get());
    return write_output_or_stdout(out_path, rendered);
}

int cmd_template(int argc, char **argv) {
    std::string model_path;
    std::string out_path;
    eidos_template_dialect_t dialect = EIDOS_TEMPLATE_JINJA2;
    bool after_dd = false;
    static constexpr std::array<std::string_view, 5> kTmplFlags = {
        "-m", "--model", "--dialect", "-o", "--output"
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") { after_dd = true; continue; }
        if (after_dd || !raw.starts_with("-")) {
            if (model_path.empty()) {
                model_path = std::string(raw);
                continue;
            }
            std::cerr << "Error: unexpected positional argument '" << raw << "'\n";
            return 1;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (arg == "--model" || arg == "-m") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            model_path = std::string(val);
        } else if (arg == "--dialect") {
            std::string_view d;
            if (!take_flag_value(i, argc, argv, pf, d)) return 1;
            if (d == "jinja2") dialect = EIDOS_TEMPLATE_JINJA2;
            else if (d == "mustache") dialect = EIDOS_TEMPLATE_MUSTACHE;
            else {
                std::cerr << "Error: unknown dialect '" << d << "' (expected jinja2 or mustache)\n";
                return 1;
            }
        } else if (arg == "--output" || arg == "-o") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "-h" || arg == "--help") {
            print_help_template();
            return 0;
        } else {
            print_unknown_option_error(raw, kTmplFlags, "template");
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'template' requires --model <rules.json> (or positional <rules.json>)\n";
        return 1;
    }
    UniqueModel model = load_model_from_file(model_path);
    if (!model) return 1;
    UniqueCString tmpl(eidos_emit_template(model.get(), dialect));
    if (!tmpl) {
        std::cerr << "Error: failed to emit template\n";
        return 1;
    }
    return write_output_or_stdout(out_path, tmpl.get(), false);
}

int cmd_export_xsel2(int argc, char **argv) {
    std::string model_path;
    std::string out_path;
    bool after_dd = false;
    static constexpr std::array<std::string_view, 4> kXselFlags = {
        "-m", "--model", "-o", "--output"
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") { after_dd = true; continue; }
        if (after_dd || !raw.starts_with("-")) {
            if (model_path.empty()) {
                model_path = std::string(raw);
                continue;
            }
            std::cerr << "Error: unexpected positional argument '" << raw << "'\n";
            return 1;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (arg == "--model" || arg == "-m") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            model_path = std::string(val);
        } else if (arg == "--output" || arg == "-o") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "-h" || arg == "--help") {
            print_help_export_xsel2();
            return 0;
        } else {
            print_unknown_option_error(raw, kXselFlags, "export-xsel2");
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'export-xsel2' requires --model <rules.json> (or positional <rules.json>)\n";
        return 1;
    }
    UniqueModel model = load_model_from_file(model_path);
    if (!model) return 1;
    UniqueCString dsl(eidos_export_xsel2_spec(model.get()));
    if (!dsl) {
        std::cerr << "Error: failed to export xsel2 spec\n";
        return 1;
    }
    return write_output_or_stdout(out_path, dsl.get(), false);
}

int cmd_export_schema(int argc, char **argv) {
    std::string model_path;
    std::string out_path;
    eidos_schema_format_t fmt = EIDOS_SCHEMA_JSON_SCHEMA;
    bool after_dd = false;
    static constexpr std::array<std::string_view, 5> kSchemaFlags = {
        "-m", "--model", "--format", "-o", "--output"
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") { after_dd = true; continue; }
        if (after_dd || !raw.starts_with("-")) {
            if (model_path.empty()) {
                model_path = std::string(raw);
                continue;
            }
            std::cerr << "Error: unexpected positional argument '" << raw << "'\n";
            return 1;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (arg == "--model" || arg == "-m") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            model_path = std::string(val);
        } else if (arg == "--format") {
            std::string_view f;
            if (!take_flag_value(i, argc, argv, pf, f)) return 1;
            if (f == "json-schema") fmt = EIDOS_SCHEMA_JSON_SCHEMA;
            else if (f == "pydantic") fmt = EIDOS_SCHEMA_PYDANTIC;
            else if (f == "typescript" || f == "ts") fmt = EIDOS_SCHEMA_TYPESCRIPT;
            else {
                std::cerr << "Error: unknown schema format '" << f
                          << "' (expected json-schema, pydantic, or typescript)\n";
                return 1;
            }
        } else if (arg == "--output" || arg == "-o") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "-h" || arg == "--help") {
            print_help_export_schema();
            return 0;
        } else {
            print_unknown_option_error(raw, kSchemaFlags, "export-schema");
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'export-schema' requires --model <rules.json> (or positional <rules.json>)\n";
        return 1;
    }
    UniqueModel model = load_model_from_file(model_path);
    if (!model) return 1;
    UniqueCString schema(eidos_export_schema(model.get(), fmt));
    if (!schema) {
        std::cerr << "Error: schema export failed or is disabled at compile time\n";
        return 1;
    }
    return write_output_or_stdout(out_path, schema.get());
}

int cmd_inspect(int argc, char **argv) {
    std::string model_path;
    std::string html_path;
    std::string out_path;
    CliCssOptions css_opt;
    bool after_dd = false;
    static constexpr std::array<std::string_view, 4> kInspectFlags = {
        "-m", "--model", "-o", "--output"
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") { after_dd = true; continue; }
        if (after_dd || !raw.starts_with("-") || raw == "-") {
            if (model_path.empty() && raw != "-") {
                model_path = std::string(raw);
            } else {
                html_path = std::string(raw);
            }
            continue;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (arg == "--model" || arg == "-m") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            model_path = std::string(val);
        } else if (arg == "--output" || arg == "-o") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (int css_rc = try_parse_css_flag(i, argc, argv, css_opt); css_rc != 0) {
            if (css_rc < 0) return 1;
        } else if (arg == "-h" || arg == "--help") {
            print_help_inspect();
            return 0;
        } else {
            print_unknown_option_error(raw, kInspectFlags, "inspect");
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'inspect' requires --model <rules.json> (or positional <rules.json>)\n";
        return 1;
    }
    std::string html;
    if (!read_single_html_or_stdin(html_path, html, "inspect")) return 1;

    UniqueModel model = load_model_from_file(model_path);
    if (!model) return 1;

    eidos_extract_options_t ext_opts = eidos_default_extract_options();
    if (!apply_css_to_extract_opts(css_opt, ext_opts)) return 1;

    UniqueCString overlay(eidos_inspect_html(model.get(), html.data(), html.size(), &ext_opts));
    if (!overlay) {
        std::cerr << "Error: inspect failed or is disabled at compile time\n";
        return 1;
    }
    return write_output_or_stdout(out_path, overlay.get());
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
int cmd_css(int argc, char **argv) {
    if (argc >= 3 && (std::string_view(argv[2]) == "-h" || std::string_view(argv[2]) == "--help")) {
        print_help_css();
        return 0;
    }
    if (argc < 3) {
        std::cerr << "Error: 'eidos css' requires a sub-action: 'analyze' or 'match'\n";
        return 1;
    }
    const std::string_view action = argv[2];
    if (action != "analyze" && action != "match") {
        std::cerr << "Error: unknown 'eidos css' action '" << action << "' (expected 'analyze' or 'match')\n";
        return 1;
    }
    std::vector<std::string> css_files;
    std::vector<std::string> html_files;
    std::string import_path;
    std::string export_path;
    std::string format = "json";
    eidos::css::CssAnalyzeConfig css_cfg;

    for (int i = 3; i < argc; ++i) {
        const ParsedFlag pf = split_flag_eq(argv[i]);
        const std::string_view arg = pf.name;
        if (arg == "--css") {
            std::string_view v;
            if (!take_flag_value(i, argc, argv, pf, v)) return 1;
            css_files.emplace_back(v);
        } else if (arg == "--base-dir") {
            std::string_view v;
            if (!take_flag_value(i, argc, argv, pf, v)) return 1;
            css_cfg.base_dir = std::string(v);
        } else if (arg == "--resolve-links" && !pf.has_inline_val) {
            css_cfg.resolve_local_links = true;
        } else if (arg == "--import" || arg == "--signatures") {
            std::string_view v;
            if (!take_flag_value(i, argc, argv, pf, v)) return 1;
            import_path = std::string(v);
        } else if (arg == "--export" || arg == "-o" || arg == "--output") {
            std::string_view v;
            if (!take_flag_value(i, argc, argv, pf, v)) return 1;
            export_path = std::string(v);
        } else if (arg == "--min-jaccard") {
            std::string_view v;
            if (!take_flag_value(i, argc, argv, pf, v)) return 1;
            if (!parse_strict_float(std::string(v).c_str(), css_cfg.min_prop_jaccard)) {
                std::cerr << "Error: invalid float for --min-jaccard\n";
                return 1;
            }
        } else if (arg == "--max-hamming") {
            std::string_view v;
            if (!take_flag_value(i, argc, argv, pf, v)) return 1;
            uint32_t u = 0;
            if (!parse_strict_uint32(std::string(v).c_str(), u) || u > 64) {
                std::cerr << "Error: invalid integer in [0, 64] for --max-hamming\n";
                return 1;
            }
            css_cfg.max_simhash_hamming = static_cast<uint8_t>(u);
        } else if (arg == "--no-inline" && !pf.has_inline_val) {
            css_cfg.include_inline_styles = false;
        } else if (arg == "--no-minified" && !pf.has_inline_val) {
            css_cfg.detect_minified = false;
        } else if (arg == "--format") {
            std::string_view v;
            if (!take_flag_value(i, argc, argv, pf, v)) return 1;
            format = std::string(v);
        } else if (arg == "-h" || arg == "--help") {
            print_help_css();
            return 0;
        } else if (std::string_view(argv[i]).starts_with("-") && std::string_view(argv[i]) != "-") {
            print_unknown_option_error(argv[i], {}, "css");
            return 1;
        } else {
            html_files.emplace_back(argv[i]);
        }
    }

    std::vector<std::string> css_bufs;
    for (const auto &p : css_files) {
        std::string b;
        if (!read_file_bytes(p, b)) {
            std::cerr << "Error: cannot read CSS file '" << p << "'\n";
            return 1;
        }
        css_bufs.push_back(std::move(b));
    }
    std::vector<std::string> html_bufs;
    for (const auto &p : html_files) {
        std::string b;
        if (!read_file_bytes(p, b)) {
            std::cerr << "Error: cannot read HTML file '" << p << "'\n";
            return 1;
        }
        html_bufs.push_back(std::move(b));
    }

    eidos::css::CssSignatureStore ref_store;
    const eidos::css::CssSignatureStore *ref_ptr = nullptr;
    if (!import_path.empty()) {
        std::string sig_json;
        if (!read_file_bytes(import_path, sig_json)) {
            std::cerr << "Error: cannot read signatures file '" << import_path << "'\n";
            return 1;
        }
        std::string err;
        if (!eidos::css::import_signatures_json(sig_json, ref_store, &err)) {
            std::cerr << "Error: invalid signatures JSON: " << err << "\n";
            return 1;
        }
        ref_ptr = &ref_store;
    }

    std::vector<std::string_view> css_views;
    css_views.reserve(css_bufs.size());
    for (const auto &s : css_bufs) css_views.emplace_back(s);
    std::vector<std::string_view> html_views;
    html_views.reserve(html_bufs.size());
    for (const auto &s : html_bufs) html_views.emplace_back(s);

    if (action == "match") {
        if (ref_ptr == nullptr) {
            std::cerr << "Error: 'eidos css match' requires --signatures <sigs.json>\n";
            return 1;
        }
        auto obs = eidos::css::analyze_css_and_html(css_views, html_views, nullptr, css_cfg);
        auto matched = eidos::css::match_classes_to_groups(
            obs, *ref_ptr, css_cfg.min_prop_jaccard, css_cfg.max_simhash_hamming);
        std::cout << "{\n";
        size_t idx = 0;
        for (const auto &[k, v] : matched) {
            std::cout << "  " << json_escape_string(k) << ": " << json_escape_string(v);
            if (++idx < matched.size()) std::cout << ",";
            std::cout << "\n";
        }
        std::cout << "}\n";
        return 0;
    }

    auto store = eidos::css::analyze_css_and_html(css_views, html_views, ref_ptr, css_cfg);
    const std::string out_json = eidos::css::export_signatures_json(store);
    if (!export_path.empty()) {
        if (!write_file_bytes(export_path, out_json)) {
            std::cerr << "Error: cannot write signatures to '" << export_path << "'\n";
            return 1;
        }
    }
    if (format == "text") {
        std::cout << "Signatures: " << store.signatures.size()
                  << ", Groups: " << store.groups.size()
                  << ", Inline: " << store.inline_signatures.size() << "\n";
        for (const auto &g : store.groups) {
            std::cout << "  [" << g.group_id << "] members=";
            for (size_t k = 0; k < g.members.size(); ++k) {
                if (k > 0) std::cout << ",";
                std::cout << g.members[k];
            }
            std::cout << "\n";
        }
    } else if (export_path.empty()) {
        std::cout << out_json;
    }
    return 0;
}
#endif

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }
    const std::string_view subcmd = argv[1];
    if (subcmd == "-h" || subcmd == "--help") { print_usage(); return 0; }
    if (subcmd == "-V" || subcmd == "--version") { print_version(); return 0; }
    if (subcmd == "help") return cmd_help(argc, argv);
    if (subcmd == "run") return cmd_run(argc, argv);
    if (subcmd == "fit") return cmd_fit(argc, argv);
    if (subcmd == "extract") return cmd_extract(argc, argv);
    if (subcmd == "bind") return cmd_bind(argc, argv);
    if (subcmd == "distill") return cmd_distill(argc, argv);
    if (subcmd == "template") return cmd_template(argc, argv);
    if (subcmd == "export-xsel2") return cmd_export_xsel2(argc, argv);
    if (subcmd == "export-schema") return cmd_export_schema(argc, argv);
    if (subcmd == "inspect") return cmd_inspect(argc, argv);
    if (subcmd == "context") return cmd_context(argc, argv);
    if (subcmd == "completions") return cmd_completions(argc, argv);
#ifdef EIDOS_HAS_CSS_SIGNATURES
    if (subcmd == "css") return cmd_css(argc, argv);
#endif

    std::cerr << "Error: unknown subcommand '" << subcmd << "'\n";
    static constexpr std::array<std::string_view, 13> kSubcommands = {
        "run", "fit", "extract", "bind", "distill", "template",
        "export-xsel2", "export-schema", "inspect", "context", "css", "completions", "help"
    };
    const std::string_view hint = suggest_closest(subcmd, kSubcommands, 3);
    if (!hint.empty()) {
        std::cerr << "Did you mean '" << hint << "'?\n";
    }
    std::cerr << "Run 'eidos --help' to see available commands.\n";
    return 1;
}
