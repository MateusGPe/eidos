#pragma once

#include "cli_term.hpp"
#include "eidos.h"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.h"
#endif

#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace eidos_cli {

struct ModelDeleter {
    void operator()(eidos_model_t *m) const noexcept { eidos_free_model(m); }
};
struct StringDeleter {
    void operator()(char *s) const noexcept { eidos_free_string(s); }
};
struct ContextDeleter {
    void operator()(eidos_context_t *c) const noexcept { eidos_context_free(c); }
};
using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;
using UniqueCString = std::unique_ptr<char, StringDeleter>;
using UniqueContext = std::unique_ptr<eidos_context_t, ContextDeleter>;

#ifdef EIDOS_HAS_CSS_SIGNATURES
struct CssStoreDeleter {
    void operator()(eidos_css_store_t *s) const noexcept { eidos_css_store_free(s); }
};
using UniqueCssStore = std::unique_ptr<eidos_css_store_t, CssStoreDeleter>;
#endif

inline bool read_file_bytes(const std::string &path, std::string &out) {
    if (path == "-") {
        std::ostringstream ss;
        ss << std::cin.rdbuf();
        out = ss.str();
        return true;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    return true;
}

inline bool write_file_bytes(const std::string &path, std::string_view content) {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    return ofs.good();
}

inline bool parse_strict_float(const char *s, float &out) {
    if (!s || *s == '\0') return false;
    errno = 0;
    char *end = nullptr;
    float v = std::strtof(s, &end);
    if (errno == ERANGE || end == s || *end != '\0') return false;
    out = v;
    return true;
}

inline bool parse_strict_uint32(const char *s, uint32_t &out) {
    if (!s || *s == '\0' || s[0] == '-') return false;
    errno = 0;
    char *end = nullptr;
    unsigned long v = std::strtoul(s, &end, 10);
    if (errno == ERANGE || end == s || *end != '\0' || v > 0xFFFFFFFFul) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

inline std::string json_escape_string(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

struct CliCssOptions {
    bool enabled = false;
    std::vector<std::string> css_files;
    std::string css_store_path;
    std::string base_dir;
    bool resolve_links = false;
    float min_prop_jaccard = 0.75f;
    uint8_t max_simhash_hamming = 14;
    bool include_inline_styles = true;
    bool detect_minified = true;

    std::vector<std::string> css_bufs;
    std::vector<const char *> css_ptrs;
    std::vector<size_t> css_lens;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    eidos_css_config_t css_cfg = eidos_css_default_config();
    UniqueCssStore store;
#endif
};

// Returns: 0 = not a css flag, 1 = consumed, -1 = error
inline int try_parse_css_flag(int &i, int argc, char **argv, CliCssOptions &opt) {
    const ParsedFlag pf = split_flag_eq(argv[i]);
    const std::string_view arg = pf.name;
    if (arg == "--css-canonicalize" && !pf.has_inline_val) {
        opt.enabled = true;
        return 1;
    }
    if (arg == "--css-resolve-links" && !pf.has_inline_val) {
        opt.enabled = true;
        opt.resolve_links = true;
        return 1;
    }
    if (arg == "--css-no-inline" && !pf.has_inline_val) {
        opt.enabled = true;
        opt.include_inline_styles = false;
        return 1;
    }
    if (arg == "--css-no-minified" && !pf.has_inline_val) {
        opt.enabled = true;
        opt.detect_minified = false;
        return 1;
    }
    if (arg == "--css") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        opt.enabled = true;
        opt.css_files.emplace_back(val);
        return 1;
    }
    if (arg == "--css-store") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        opt.enabled = true;
        opt.css_store_path = std::string(val);
        return 1;
    }
    if (arg == "--css-base-dir") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        opt.enabled = true;
        opt.base_dir = std::string(val);
        return 1;
    }
    if (arg == "--css-min-jaccard") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        float v = 0.0f;
        if (!parse_strict_float(std::string(val).c_str(), v)) {
            std::cerr << "Error: invalid float for --css-min-jaccard\n";
            return -1;
        }
        opt.enabled = true;
        opt.min_prop_jaccard = v;
        return 1;
    }
    if (arg == "--css-max-hamming") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        uint32_t v = 0;
        if (!parse_strict_uint32(std::string(val).c_str(), v) || v > 64) {
            std::cerr << "Error: invalid integer in [0, 64] for --css-max-hamming\n";
            return -1;
        }
        opt.enabled = true;
        opt.max_simhash_hamming = static_cast<uint8_t>(v);
        return 1;
    }
    return 0;
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
inline bool load_cli_css_options(CliCssOptions &opt) {
    opt.css_bufs.clear();
    opt.css_ptrs.clear();
    opt.css_lens.clear();
    opt.css_bufs.reserve(opt.css_files.size());
    for (const auto &p : opt.css_files) {
        std::string b;
        if (!read_file_bytes(p, b)) {
            std::cerr << "Error: cannot read CSS file '" << p << "'\n";
            return false;
        }
        opt.css_bufs.push_back(std::move(b));
    }
    for (const auto &b : opt.css_bufs) {
        opt.css_ptrs.push_back(b.data());
        opt.css_lens.push_back(b.size());
    }
    if (!opt.css_store_path.empty()) {
        std::string sjson;
        if (!read_file_bytes(opt.css_store_path, sjson)) {
            std::cerr << "Error: cannot read CSS store '" << opt.css_store_path << "'\n";
            return false;
        }
        opt.store.reset(eidos_css_import_json(sjson.data(), sjson.size()));
        if (!opt.store) {
            std::cerr << "Error: invalid CSS store JSON '" << opt.css_store_path << "'\n";
            return false;
        }
    }
    opt.css_cfg = eidos_css_default_config();
    opt.css_cfg.min_prop_jaccard = opt.min_prop_jaccard;
    opt.css_cfg.max_simhash_hamming = opt.max_simhash_hamming;
    opt.css_cfg.include_inline_styles = opt.include_inline_styles;
    opt.css_cfg.detect_minified = opt.detect_minified;
    opt.css_cfg.resolve_local_links = opt.resolve_links;
    opt.css_cfg.base_dir = opt.base_dir.empty() ? nullptr : opt.base_dir.c_str();
    return true;
}
#endif

enum class ContextOpKind {
    MergeFile,
    ReplaceFile,
    SetKeyVal,
    AddListItem
};

struct ContextOp {
    ContextOpKind kind;
    std::string arg1;
    std::string arg2;
};

struct CliContextOptions {
    std::vector<ContextOp> ops;
    bool empty() const noexcept { return ops.empty(); }
};

enum class ContextKeyType {
    Unknown,
    List,
    StringMap,
    StringListMap,
    StringScalar,
    FloatScalar,
    UintScalar
};

inline ContextKeyType classify_context_key(std::string_view key) noexcept {
    if (key == "currency_prefixes" ||
        key == "purchase_cues" ||
        key == "purchase_cue_regexes" ||
        key == "non_price_number_exclusions" ||
        key == "non_price_number_exclusion_regexes" ||
        key == "generic_classes" ||
        key == "utility_class_prefixes" ||
        key == "non_semantic_class_prefixes" ||
        key == "non_semantic_exact_classes" ||
        key == "non_semantic_class_regexes" ||
        key == "plumbing_exact_attrs" ||
        key == "analytics_attr_prefixes" ||
        key == "analytics_attr_regexes" ||
        key == "transient_state_classes" ||
        key == "transient_state_class_prefixes" ||
        key == "transient_state_class_substrings" ||
        key == "transient_state_class_regexes" ||
        key == "hashed_class_regexes" ||
        key == "css_short_semantic_tokens" ||
        key == "css_semantic_prefixes" ||
        key == "css_hash_prefixes" ||
        key == "css_semantic_bigrams") {
        return ContextKeyType::List;
    }
    if (key == "tag_slot_names" || key == "type_slot_names") {
        return ContextKeyType::StringMap;
    }
    if (key == "type_pattern_regexes") {
        return ContextKeyType::StringListMap;
    }
    if (key == "default_slot_name") {
        return ContextKeyType::StringScalar;
    }
    if (key == "type_inference_min_ratio" || key == "css_obfuscation_threshold") {
        return ContextKeyType::FloatScalar;
    }
    if (key == "css_min_hash_length" || key == "css_max_utility_length") {
        return ContextKeyType::UintScalar;
    }
    return ContextKeyType::Unknown;
}

// Returns: 0 = not a context flag, 1 = consumed, -1 = error
inline int try_parse_context_flag(int &i, int argc, char **argv, CliContextOptions &opt) {
    const ParsedFlag pf = split_flag_eq(argv[i]);
    const std::string_view arg = pf.name;
    if (arg == "--context") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        opt.ops.push_back({ContextOpKind::MergeFile, std::string(val), {}});
        return 1;
    }
    if (arg == "--context-replace") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        opt.ops.push_back({ContextOpKind::ReplaceFile, std::string(val), {}});
        return 1;
    }
    if (arg == "--context-set") {
        std::string_view kv;
        if (!take_flag_value(i, argc, argv, pf, kv)) return -1;
        const size_t eq = kv.find('=');
        if (eq == std::string_view::npos || eq == 0) {
            std::cerr << "Error: --context-set must be formatted as key=value\n";
            return -1;
        }
        opt.ops.push_back({
            ContextOpKind::SetKeyVal,
            std::string(kv.substr(0, eq)),
            std::string(kv.substr(eq + 1))
        });
        return 1;
    }
    if (arg == "--context-add") {
        std::string_view kv;
        if (!take_flag_value(i, argc, argv, pf, kv)) return -1;
        const size_t eq = kv.find('=');
        if (eq == std::string_view::npos || eq == 0) {
            std::cerr << "Error: --context-add must be formatted as list_key=item\n";
            return -1;
        }
        opt.ops.push_back({
            ContextOpKind::AddListItem,
            std::string(kv.substr(0, eq)),
            std::string(kv.substr(eq + 1))
        });
        return 1;
    }
    return 0;
}

inline bool apply_context_ops(eidos_context_t *ctx, const CliContextOptions &opt) {
    for (const auto &op : opt.ops) {
        switch (op.kind) {
            case ContextOpKind::MergeFile:
            case ContextOpKind::ReplaceFile: {
                std::string json_buf;
                if (!read_file_bytes(op.arg1, json_buf)) {
                    std::cerr << "Error: cannot read context file '" << op.arg1 << "'\n";
                    return false;
                }
                const bool merge = (op.kind == ContextOpKind::MergeFile);
                if (!eidos_context_load_json(ctx, json_buf.data(), json_buf.size(), merge)) {
                    std::cerr << "Error: invalid context JSON in '" << op.arg1 << "'\n";
                    return false;
                }
                break;
            }
            case ContextOpKind::SetKeyVal: {
                const ContextKeyType kt = classify_context_key(op.arg1);
                if (kt == ContextKeyType::Unknown) {
                    std::cerr << "Error: unknown RuntimeContext key '" << op.arg1 << "'\n";
                    return false;
                }
                if (kt == ContextKeyType::FloatScalar) {
                    float v = 0.0f;
                    if (!parse_strict_float(op.arg2.c_str(), v) ||
                        !eidos_context_set_float(ctx, op.arg1.c_str(), v)) {
                        std::cerr << "Error: invalid float value '" << op.arg2
                                  << "' for '" << op.arg1 << "'\n";
                        return false;
                    }
                    break;
                }
                if (kt == ContextKeyType::UintScalar) {
                    uint32_t v = 0;
                    if (!parse_strict_uint32(op.arg2.c_str(), v) ||
                        !eidos_context_set_uint(ctx, op.arg1.c_str(), v)) {
                        std::cerr << "Error: invalid unsigned integer value '" << op.arg2
                                  << "' for '" << op.arg1 << "'\n";
                        return false;
                    }
                    break;
                }
                std::string val_json = op.arg2;
                if (kt == ContextKeyType::StringScalar &&
                    (val_json.empty() || val_json.front() != '"')) {
                    val_json = json_escape_string(op.arg2);
                }
                std::string patch = "{\"" + op.arg1 + "\":" + val_json + "}";
                if (!eidos_context_load_json(ctx, patch.data(), patch.size(), true)) {
                    std::cerr << "Error: invalid JSON value '" << op.arg2
                              << "' for RuntimeContext key '" << op.arg1 << "'\n";
                    return false;
                }
                break;
            }
            case ContextOpKind::AddListItem: {
                if (!eidos_context_add_list_item(ctx, op.arg1.c_str(), op.arg2.c_str())) {
                    std::cerr << "Error: '" << op.arg1
                              << "' is not a valid RuntimeContext list key\n";
                    return false;
                }
                break;
            }
        }
    }
    return true;
}

inline UniqueContext build_cli_context(const CliContextOptions &opt) {
    UniqueContext ctx(eidos_context_create());
    if (!ctx) {
        std::cerr << "Error: failed to create RuntimeContext\n";
        return nullptr;
    }
    if (!apply_context_ops(ctx.get(), opt)) {
        return nullptr;
    }
    return ctx;
}

// Returns: 0 = not a diag flag, 1 = consumed, -1 = error
inline int try_parse_diag_flag(int &i, int argc, char **argv, eidos_diag_config_t &diag) {
    const ParsedFlag pf = split_flag_eq(argv[i]);
    const std::string_view arg = pf.name;
    if (arg == "--min-fill-rate") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        if (!parse_strict_float(std::string(val).c_str(), diag.min_required_fill_rate)) {
            std::cerr << "Error: invalid float for --min-fill-rate\n";
            return -1;
        }
        return 1;
    }
    if (arg == "--min-type-conformance") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        if (!parse_strict_float(std::string(val).c_str(), diag.min_type_conformance)) {
            std::cerr << "Error: invalid float for --min-type-conformance\n";
            return -1;
        }
        return 1;
    }
    if (arg == "--max-simhash-hamming") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        uint32_t v = 0;
        if (!parse_strict_uint32(std::string(val).c_str(), v) || v > 64) {
            std::cerr << "Error: invalid integer in [0, 64] for --max-simhash-hamming\n";
            return -1;
        }
        diag.max_simhash_hamming = static_cast<uint8_t>(v);
        return 1;
    }
    if (arg == "--min-records") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        if (!parse_strict_uint32(std::string(val).c_str(), diag.min_record_count)) {
            std::cerr << "Error: invalid unsigned integer for --min-records\n";
            return -1;
        }
        return 1;
    }
    if (arg == "--max-cardinality-drop") {
        std::string_view val;
        if (!take_flag_value(i, argc, argv, pf, val)) return -1;
        if (!parse_strict_float(std::string(val).c_str(), diag.max_cardinality_drop_ratio)) {
            std::cerr << "Error: invalid float for --max-cardinality-drop\n";
            return -1;
        }
        return 1;
    }
    return 0;
}

} // namespace eidos_cli
