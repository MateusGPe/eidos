#pragma once

#include "cli_help.hpp"
#include "cli_io.hpp"
#include "cli_options.hpp"
#include "cli_presets.hpp"
#include "eidos.h"

#include <array>
#include <iostream>
#include <string>
#include <string_view>

namespace eidos_cli {

inline int cmd_help(int argc, char **argv) {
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
    if (topic == "export-selectors") { print_help_export_selectors(); return 0; }
    if (topic == "inspect") { print_help_inspect(); return 0; }
    if (topic == "context") { print_help_context(); return 0; }
    if (topic == "presets") { print_help_presets(); return 0; }
    if (topic == "completions") { print_help_completions(); return 0; }
#ifdef EIDOS_HAS_CSS_SIGNATURES
    if (topic == "css") { print_help_css(); return 0; }
#endif
    if (topic == "-h" || topic == "--help" || topic == "help") {
        print_usage();
        return 0;
    }
    std::cerr << "Error: unknown help topic '" << topic << "'\n";
    static constexpr std::array<std::string_view, 15> kTopics = {
        "run", "fit", "extract", "bind", "distill", "template",
        "export-xsel2", "export-schema", "export-selectors", "inspect", "context", "presets", "css", "completions", "help"
    };
    const std::string_view hint = suggest_closest(topic, kTopics, 3);
    if (!hint.empty()) {
        std::cerr << "Did you mean '" << hint << "'?\n";
    }
    std::cerr << "\n";
    print_usage();
    return 1;
}

inline int cmd_context(int argc, char **argv) {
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

inline int cmd_distill(int argc, char **argv) {
    eidos_distill_config_t cfg = eidos_default_distill_config();
    std::string html_path;
    std::string out_path;
    CliContextOptions ctx_opt;
    CliCssOptions css_opt;
    bool after_dd = false;

    static constexpr std::array<std::string_view, 9> kDistillFlags = {
        "-o", "--output", "--preset", "--format", "--top-k", "--max-instances",
        "--max-text", "--max-bytes", "--keep-hashed-classes"
    };

    const PresetSpec *preset = nullptr;
    if (int prc = prescan_preset_arg(argc, argv, 2, preset); prc < 0) {
        return 1;
    } else if (prc > 0 && preset) {
        apply_preset_to_distill(*preset, cfg);
        apply_preset_context(*preset, ctx_opt);
        apply_preset_css(*preset, css_opt);
    }

    for (int i = 2; i < argc; ++i) {
        const std::string_view raw = argv[i];
        if (!after_dd && raw == "--") { after_dd = true; continue; }
        if (after_dd || !raw.starts_with("-") || raw == "-") {
            html_path = std::string(raw);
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
        } else if (arg == "--cetd" && !pf.has_inline_val) {
            cfg.enable_cetd_boilerplate_removal = true;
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

inline int cmd_bind(int argc, char **argv) {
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

inline int cmd_template(int argc, char **argv) {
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

inline int cmd_export_xsel2(int argc, char **argv) {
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

inline int cmd_export_schema(int argc, char **argv) {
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

inline int cmd_export_selectors(int argc, char **argv) {
    FitParseState st;
    std::string model_path;
    std::vector<std::string> inputs;
    std::string out_path;
    eidos_selector_options_t sel_opts = eidos_default_selector_options();
    JsonPrettyMode pretty_mode = JsonPrettyMode::Auto;
    bool after_dd = false;
    static constexpr std::array<std::string_view, 9> kSelFlags = {
        "-m", "--model", "--preset", "--format", "--xpath", "--pretty", "--compact", "-o", "--output"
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
        if (!after_dd && raw == "--") { after_dd = true; continue; }
        if (after_dd || !raw.starts_with("-") || raw == "-") {
            inputs.emplace_back(raw);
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
        } else if (arg == "--format") {
            std::string_view f;
            if (!take_flag_value(i, argc, argv, pf, f)) return 1;
            if (f == "json") sel_opts.format = EIDOS_SELECTOR_JSON;
            else if (f == "text") sel_opts.format = EIDOS_SELECTOR_TEXT;
            else {
                std::cerr << "Error: unknown selector format '" << f
                          << "' (expected json or text)\n";
                return 1;
            }
        } else if (arg == "--xpath" && !pf.has_inline_val) {
            sel_opts.include_xpath = true;
        } else if (arg == "--pretty" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Pretty;
        } else if (arg == "--compact" && !pf.has_inline_val) {
            pretty_mode = JsonPrettyMode::Compact;
        } else if (arg == "--output" || arg == "-o") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            out_path = std::string(val);
        } else if (arg == "-h" || arg == "--help") {
            print_help_export_selectors();
            return 0;
        } else if (int frc = try_parse_fit_flag(i, argc, argv, st); frc != 0) {
            if (frc < 0) return 1;
        } else {
            print_unknown_option_error(raw, kSelFlags, "export-selectors");
            return 1;
        }
    }

    // Convenience: treat a single positional *.json file as --model.
    if (model_path.empty() && inputs.size() == 1 && inputs[0].ends_with(".json")) {
        model_path = inputs[0];
        inputs.clear();
    }

    UniqueModel model;
    if (!model_path.empty()) {
        if (!inputs.empty()) {
            std::cerr << "Error: unexpected positional arguments with --model\n";
            return 1;
        }
        model = load_model_from_file(model_path);
        if (!model) return 1;
    } else {
        std::vector<std::string> html_contents;
        if (!read_html_inputs_or_stdin(inputs, html_contents, "export-selectors")) return 1;
        std::vector<const char *> ptrs;
        std::vector<size_t> lens;
        ptrs.reserve(html_contents.size());
        lens.reserve(html_contents.size());
        for (const auto &s : html_contents) {
            ptrs.push_back(s.data());
            lens.push_back(s.size());
        }
        if (!st.finalize_config()) return 1;
        model.reset(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &st.cfg));
        if (!model) {
            std::cerr << "Error: failed to induce schema from provided HTML document(s)\n";
            return 1;
        }
    }

    UniqueCString exported(eidos_export_selectors(model.get(), &sel_opts));
    if (!exported) {
        std::cerr << "Error: selector export failed\n";
        return 1;
    }
    std::string payload(exported.get());
    if (sel_opts.format == EIDOS_SELECTOR_JSON && resolve_pretty(pretty_mode, out_path)) {
        payload = pretty_print_json(payload);
        if (!payload.empty() && payload.back() != '\n') payload.push_back('\n');
    } else if (sel_opts.format == EIDOS_SELECTOR_JSON && !payload.empty() && payload.back() != '\n') {
        payload.push_back('\n');
    }
    return write_output_or_stdout(out_path, payload);
}

inline int cmd_inspect(int argc, char **argv) {
    std::string model_path;
    std::string html_path;
    std::string out_path;
    CliCssOptions css_opt;
    bool after_dd = false;
    static constexpr std::array<std::string_view, 5> kInspectFlags = {
        "-m", "--model", "-o", "--output", "--preset"
    };

    const PresetSpec *preset = nullptr;
    if (int prc = prescan_preset_arg(argc, argv, 2, preset); prc < 0) {
        return 1;
    } else if (prc > 0 && preset) {
        apply_preset_css(*preset, css_opt);
    }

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

} // namespace eidos_cli
