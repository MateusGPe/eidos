#pragma once

#include "cli_cmd_fit.hpp"
#include "cli_format.hpp"
#include "cli_help.hpp"
#include "cli_io.hpp"
#include "cli_options.hpp"
#include "cli_presets.hpp"
#include "eidos.h"

#include <array>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace eidos_cli {

inline int run_extract_on_buffers(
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

inline int cmd_extract(int argc, char **argv) {
    std::string model_path;
    std::string out_path;
    std::vector<std::string> html_files;
    bool diagnostics = false;
    bool strict = false;
    bool normalize_values = false;
    bool bipartite_slot_matching = false;
    std::string base_url;
    OutputFormat fmt = OutputFormat::Json;
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    bool quiet = false;
    bool verbose = false;
    bool after_dd = false;
    eidos_diag_config_t diag_cfg = eidos_default_diag_config();
    CliCssOptions css_opt;

    static constexpr std::array<std::string_view, 17> kExtractFlags = {
        "-m", "--model", "-o", "--output", "--preset", "--format", "--pretty", "--compact",
        "--normalize", "--base-url", "--diagnostics", "--strict", "-q", "--quiet",
        "-v", "--verbose", "--min-records"
    };

    const PresetSpec *preset = nullptr;
    if (int prc = prescan_preset_arg(argc, argv, 2, preset); prc < 0) {
        return 1;
    } else if (prc > 0 && preset) {
        apply_preset_to_extract(*preset, strict, diagnostics, normalize_values, bipartite_slot_matching, diag_cfg);
        apply_preset_css(*preset, css_opt);
    }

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
        if (int prc = try_skip_preset_flag(i, argc, argv); prc != 0) {
            if (prc < 0) return 1;
        } else if (arg == "--model" || arg == "-m") {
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
        } else if (arg == "--bipartite-slot-matching" && !pf.has_inline_val) {
            bipartite_slot_matching = true;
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
    ext_opts.enable_bipartite_slot_matching = bipartite_slot_matching;
    ext_opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
    if (diagnostics || strict) ext_opts.diag_cfg = &diag_cfg;
    if (!apply_css_to_extract_opts(css_opt, ext_opts)) return 1;

    return run_extract_on_buffers(
        model.get(), html_files, html_contents, ext_opts,
        diagnostics, strict, fmt, resolve_pretty(pretty_mode, out_path),
        out_path, quiet, verbose);
}

inline int cmd_run(int argc, char **argv) {
    FitParseState st;
    std::vector<std::string> train_files;
    std::vector<std::string> target_files;
    std::string save_model_path;
    std::string save_selectors_path;
    std::string out_path;
    OutputFormat fmt = OutputFormat::Json;
    bool format_selectors = false;
    bool include_xpath = false;
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    bool normalize_values = false;
    bool bipartite_slot_matching = false;
    std::string base_url;
    bool quiet = false;
    bool verbose = false;
    bool after_dd = false;

    static constexpr std::array<std::string_view, 17> kRunFlags = {
        "--on", "--preset", "--save-model", "--save-selectors", "--xpath", "-o", "--output", "--format",
        "--pretty", "--compact", "--normalize", "--base-url", "--seed", "--labeled-seed",
        "--mode", "-q", "-v"
    };

    const PresetSpec *preset = nullptr;
    if (int prc = prescan_preset_arg(argc, argv, 2, preset); prc < 0) {
        return 1;
    } else if (prc > 0 && preset) {
        bool dummy_strict = false;
        bool dummy_diag = false;
        eidos_diag_config_t dummy_diag_cfg = eidos_default_diag_config();
        apply_preset_to_fit(*preset, st.cfg);
        apply_preset_to_extract(*preset, dummy_strict, dummy_diag, normalize_values, bipartite_slot_matching, dummy_diag_cfg);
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
            train_files.emplace_back(raw);
            continue;
        }
        const ParsedFlag pf = split_flag_eq(raw);
        const std::string_view arg = pf.name;
        if (int prc = try_skip_preset_flag(i, argc, argv); prc != 0) {
            if (prc < 0) return 1;
        } else if (arg == "--on") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            target_files.emplace_back(val);
        } else if (arg == "--save-model") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            save_model_path = std::string(val);
        } else if (arg == "--save-selectors") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            save_selectors_path = std::string(val);
        } else if (arg == "--xpath" && !pf.has_inline_val) {
            include_xpath = true;
        } else if (arg == "-o" || arg == "--output") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "--format") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            if (val == "selectors") {
                format_selectors = true;
            } else if (!parse_output_format(val, fmt)) {
                std::cerr << "Error: unknown format '" << val
                          << "' (expected json, jsonl, csv, table, or selectors)\n";
                return 1;
            } else {
                format_selectors = false;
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
        } else if (arg == "--bipartite-slot-matching" && !pf.has_inline_val) {
            bipartite_slot_matching = true;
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

    if (!save_selectors_path.empty() || format_selectors) {
        eidos_selector_options_t sel_opts = eidos_default_selector_options();
        sel_opts.format = EIDOS_SELECTOR_JSON;
        sel_opts.include_xpath = include_xpath;
        UniqueCString sel_json(eidos_export_selectors(model.get(), &sel_opts));
        if (!sel_json) {
            std::cerr << "Error: failed to export selectors\n";
            return 1;
        }
        std::string payload(sel_json.get());
        if (resolve_pretty(pretty_mode, format_selectors ? out_path : save_selectors_path)) {
            payload = pretty_print_json(payload);
        }
        if (!payload.empty() && payload.back() != '\n') payload.push_back('\n');
        if (!save_selectors_path.empty() && !write_file_bytes(save_selectors_path, payload)) {
            std::cerr << "Error: failed to write saved selectors to '" << save_selectors_path << "'\n";
            return 1;
        }
        if (format_selectors) {
            return write_output_or_stdout(out_path, payload);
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
    ext_opts.enable_bipartite_slot_matching = bipartite_slot_matching;
    ext_opts.base_url = base_url.empty() ? nullptr : base_url.c_str();
    if (!apply_css_to_extract_opts(st.css_opt, ext_opts)) return 1;

    return run_extract_on_buffers(
        model.get(), target_files, target_contents, ext_opts,
        false, false, fmt, resolve_pretty(pretty_mode, out_path),
        out_path, quiet, verbose);
}

} // namespace eidos_cli
