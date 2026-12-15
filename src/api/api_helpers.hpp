#pragma once

#include "common/portability.hpp"
#include "eval/record_extractor.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos.h"
#include "eidos_css.h"
#include "css/css_internal.hpp"
#endif

#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace eidos::api {

[[nodiscard]] inline bool is_ascii_blank(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (!common::ascii_isspace(c)) {
            return false;
        }
    }
    return true;
}

/// Per-thread reusable scratch buffers for stateless C ABI extract/distill calls.
/// Eliminates per-call heap allocations while preserving thread safety with zero locking.
struct ExtractScratch {
    StringInterner interner;
    FlatDom flat;
    IngestScratch ingest;
    eval::EvalWorkspace eval_ws;

    void reset() {
        // Trim oversized buffers from outlier multi-MB documents so RSS does not stay pinned.
        constexpr size_t kMaxNodesCap = 262144;
        constexpr size_t kMaxArenaCap = 16 * 1024 * 1024;
        if (flat.nodes.capacity() > kMaxNodesCap) {
            FlatDom{}.nodes.swap(flat.nodes);
            FlatDom{}.class_token_ids.swap(flat.class_token_ids);
            FlatDom{}.attrs.swap(flat.attrs);
        }
        if (flat.text_arena.capacity() > kMaxArenaCap) {
            std::string{}.swap(flat.text_arena);
        }
        if (eval_ws.json_out.capacity() > kMaxArenaCap) {
            std::string{}.swap(eval_ws.json_out);
        }
        interner.clear();
        flat.clear();
    }
};

[[nodiscard]] inline ExtractScratch &thread_extract_scratch() {
    thread_local ExtractScratch scratch;
    scratch.reset();
    return scratch;
}

#ifdef EIDOS_HAS_CSS_SIGNATURES
[[nodiscard]] inline std::vector<std::string_view> collect_css_views(
    const char **css_buffers,
    const size_t *css_lens,
    size_t count) {
    std::vector<std::string_view> views;
    if (css_buffers == nullptr || count == 0) {
        return views;
    }
    views.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        if (css_buffers[i] != nullptr) {
            const size_t len = (css_lens != nullptr) ? css_lens[i] : std::strlen(css_buffers[i]);
            if (len > 0) {
                views.emplace_back(css_buffers[i], len);
            }
        }
    }
    return views;
}

[[nodiscard]] inline css::CssAnalyzeConfig to_cpp_css_cfg(const eidos_css_config_t *cfg) {
    css::CssAnalyzeConfig out;
    if (cfg != nullptr) {
        out.min_prop_jaccard = cfg->min_prop_jaccard;
        out.max_simhash_hamming = cfg->max_simhash_hamming;
        out.include_inline_styles = cfg->include_inline_styles;
        out.resolve_local_links = cfg->resolve_local_links;
        if (cfg->base_dir != nullptr) {
            out.base_dir = cfg->base_dir;
        }
        out.detect_minified = cfg->detect_minified;
    }
    return out;
}

inline void canonicalize_fit_doms(
    const char **css_buffers,
    const size_t *css_lens,
    size_t css_count,
    const eidos_css_store_t *ref_store,
    const eidos_css_config_t *css_cfg,
    std::span<const Document *const> docs,
    std::span<FlatDom> doms,
    StringInterner &interner,
    css::CssAnalyzeConfig &out_cfg,
    css::CssSignatureStore &out_store) {
    out_cfg = to_cpp_css_cfg(css_cfg);
    const auto css_views = collect_css_views(css_buffers, css_lens, css_count);
    const css::CssSignatureStore *ref_ptr = (ref_store != nullptr) ? &ref_store->impl : nullptr;
    out_store = css::detail::analyze_css_from_docs(
        css_views, docs, doms, interner, ref_ptr, out_cfg);

    auto class_map = (ref_ptr != nullptr)
                         ? css::match_classes_to_groups(
                               out_store, *ref_ptr, out_cfg.min_prop_jaccard, out_cfg.max_simhash_hamming)
                         : css::build_group_class_map(out_store);
    if (!class_map.empty()) {
        for (FlatDom &dom : doms) {
            css::canonicalize_flat_dom_classes(dom, interner, class_map);
        }
    }
}

inline void canonicalize_single_dom(
    const char **css_buffers,
    const size_t *css_lens,
    size_t css_count,
    const css::CssSignatureStore *ref_store,
    const css::CssAnalyzeConfig &cfg,
    const Document &doc,
    FlatDom &dom,
    StringInterner &interner) {
    const auto css_views = collect_css_views(css_buffers, css_lens, css_count);
    const Document *doc_ptr = &doc;
    const auto obs = css::detail::analyze_css_from_docs(
        css_views,
        std::span<const Document *const>(&doc_ptr, 1),
        std::span<FlatDom>(&dom, 1),
        interner,
        ref_store,
        cfg);
    const auto class_map = (ref_store != nullptr)
                               ? css::match_classes_to_groups(
                                     obs, *ref_store, cfg.min_prop_jaccard, cfg.max_simhash_hamming)
                               : css::build_group_class_map(obs);
    if (!class_map.empty()) {
        css::canonicalize_flat_dom_classes(dom, interner, class_map);
    }
}
#endif

} // namespace eidos::api
