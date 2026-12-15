#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <io.h>
#include <stdio.h>
#else
#include <unistd.h>
#endif

namespace eidos_cli {

inline bool stdin_is_tty() noexcept {
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

inline bool stdout_is_tty() noexcept {
#ifdef _WIN32
    return _isatty(_fileno(stdout)) != 0;
#else
    return isatty(STDOUT_FILENO) != 0;
#endif
}

inline bool stderr_is_tty() noexcept {
#ifdef _WIN32
    return _isatty(_fileno(stderr)) != 0;
#else
    return isatty(STDERR_FILENO) != 0;
#endif
}

inline bool color_enabled(bool stream_is_tty) noexcept {
    if (!stream_is_tty) return false;
    const char *no_color = std::getenv("NO_COLOR");
    if (no_color != nullptr && no_color[0] != '\0') return false;
    const char *term = std::getenv("TERM");
    if (term != nullptr && std::string_view(term) == "dumb") return false;
    return true;
}

struct TermStyle {
    bool color = false;

    std::string wrap(std::string_view code, std::string_view text) const {
        if (!color) return std::string(text);
        std::string out;
        out.reserve(code.size() + text.size() + 7);
        out += "\x1b[";
        out += code;
        out += "m";
        out += text;
        out += "\x1b[0m";
        return out;
    }

    std::string bold(std::string_view text) const { return wrap("1", text); }
    std::string dim(std::string_view text) const { return wrap("2", text); }
    std::string cyan(std::string_view text) const { return wrap("36", text); }
    std::string green(std::string_view text) const { return wrap("32", text); }
    std::string yellow(std::string_view text) const { return wrap("33", text); }
    std::string red(std::string_view text) const { return wrap("31", text); }
};

inline size_t levenshtein_distance(std::string_view a, std::string_view b) {
    const size_t n = a.size();
    const size_t m = b.size();
    std::vector<size_t> prev(m + 1), curr(m + 1);
    for (size_t j = 0; j <= m; ++j) prev[j] = j;
    for (size_t i = 1; i <= n; ++i) {
        curr[0] = i;
        for (size_t j = 1; j <= m; ++j) {
            const size_t cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            curr[j] = std::min({prev[j] + 1, curr[j - 1] + 1, prev[j - 1] + cost});
        }
        std::swap(prev, curr);
    }
    return prev[m];
}

inline std::string_view suggest_closest(
    std::string_view input,
    std::span<const std::string_view> candidates,
    size_t max_dist = 3) {
    std::string_view best;
    size_t best_dist = max_dist + 1;
    for (std::string_view cand : candidates) {
        const size_t d = levenshtein_distance(input, cand);
        if (d < best_dist) {
            best_dist = d;
            best = cand;
        }
    }
    return best;
}

inline void print_unknown_option_error(
    std::string_view arg,
    std::span<const std::string_view> known_flags,
    std::string_view cmd_name) {
    std::cerr << "Error: unknown option '" << arg << "'\n";
    const size_t eq = arg.find('=');
    const std::string_view flag_only = (eq == std::string_view::npos) ? arg : arg.substr(0, eq);
    if (!known_flags.empty()) {
        const std::string_view suggestion = suggest_closest(flag_only, known_flags, 3);
        if (!suggestion.empty()) {
            std::cerr << "Did you mean '" << suggestion << "'?\n";
        }
    }
    if (!cmd_name.empty()) {
        std::cerr << "Try 'eidos " << cmd_name << " --help' for more information.\n";
    }
}

struct ParsedFlag {
    std::string_view name;
    std::string_view inline_val;
    bool has_inline_val = false;
};

inline ParsedFlag split_flag_eq(std::string_view arg) noexcept {
    if (arg.starts_with("--")) {
        const size_t eq = arg.find('=');
        if (eq != std::string_view::npos) {
            return {arg.substr(0, eq), arg.substr(eq + 1), true};
        }
    }
    return {arg, {}, false};
}

// Consumes the value for a flag from either `--flag=value` or the next argv element.
inline bool take_flag_value(
    int &i,
    int argc,
    char **argv,
    const ParsedFlag &pf,
    std::string_view &out_val) {
    if (pf.has_inline_val) {
        out_val = pf.inline_val;
        return true;
    }
    if (i + 1 >= argc) {
        std::cerr << "Error: missing argument for " << pf.name << "\n";
        return false;
    }
    out_val = argv[++i];
    return true;
}

} // namespace eidos_cli
