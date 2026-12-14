#pragma once

#include "eval/record_extractor.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <cctype>
#include <string_view>

namespace eidos::api {

[[nodiscard]] inline bool is_ascii_blank(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (!std::isspace(c)) {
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

} // namespace eidos::api
