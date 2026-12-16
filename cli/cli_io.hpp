#pragma once

#include "cli_format.hpp"
#include "cli_options.hpp"
#include "cli_term.hpp"
#include "eidos.h"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.h"
#endif

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace eidos_cli {

enum class JsonPrettyMode {
    Auto,
    Pretty,
    Compact
};

inline bool resolve_pretty(JsonPrettyMode mode, const std::string &out_path) noexcept {
    if (mode == JsonPrettyMode::Pretty) return true;
    if (mode == JsonPrettyMode::Compact) return false;
    return out_path.empty() && stdout_is_tty();
}

inline int write_output_or_stdout(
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

inline UniqueModel load_model_from_file(const std::string &model_path) {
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

inline bool read_html_inputs_or_stdin(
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

inline bool read_single_html_or_stdin(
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

inline bool apply_css_to_extract_opts(CliCssOptions &css_opt, eidos_extract_options_t &ext_opts) {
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

} // namespace eidos_cli
