#pragma once

#ifdef EIDOS_HAS_CSS_SIGNATURES

#include "cli_format.hpp"
#include "cli_help.hpp"
#include "cli_options.hpp"
#include "eidos_css.h"
#include "eidos_css.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace eidos_cli {

inline int cmd_css(int argc, char **argv) {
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
        std::vector<std::string> sorted_keys;
        sorted_keys.reserve(matched.size());
        for (const auto &[k, _] : matched) {
            sorted_keys.push_back(k);
        }
        std::sort(sorted_keys.begin(), sorted_keys.end());
        std::cout << "{\n";
        for (size_t idx = 0; idx < sorted_keys.size(); ++idx) {
            const auto &k = sorted_keys[idx];
            std::cout << "  " << json_escape_string(k) << ": " << json_escape_string(matched.at(k));
            if (idx + 1 < sorted_keys.size()) std::cout << ",";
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

} // namespace eidos_cli

#endif
