#pragma once

#include "interner.hpp"
#include <Document.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace eidos {

inline constexpr uint32_t EIDOS_NO_NODE = UINT32_MAX;

enum class FlatNodeKind : uint8_t {
    ELEMENT = 0,
    TEXT = 1
};

struct FlatAttr {
    uint32_t name_id = 0;
    uint32_t value_offset = 0;
    uint32_t value_len = 0;
};

struct FlatNode {
    FlatNodeKind kind = FlatNodeKind::ELEMENT;
    uint16_t depth = 0;
    uint32_t tag_id = 0;            // Interned integer tag ID (0 for TEXT)
    uint32_t parent_idx = EIDOS_NO_NODE;
    uint32_t first_child_idx = EIDOS_NO_NODE;
    uint32_t next_sibling_idx = EIDOS_NO_NODE;
    uint32_t subtree_size = 1;      // Total nodes in subtree including self (>= 1)
    uint64_t merkle_hash = 0;       // Bottom-up structural hash
    uint64_t simhash = 0;           // 64-bit fuzzy structural shingle hash
    uint32_t text_offset = 0;       // Offset into FlatDom::text_arena
    uint32_t text_len = 0;
    uint32_t class_span_offset = 0; // Offset into FlatDom::class_token_ids
    uint16_t class_span_len = 0;
    uint32_t attr_span_offset = 0;  // Offset into FlatDom::attrs
    uint16_t attr_span_len = 0;
};

struct FlatDom {
    std::vector<FlatNode> nodes;
    std::vector<uint32_t> class_token_ids;
    std::vector<FlatAttr> attrs;
    std::string text_arena;

    void clear() noexcept {
        nodes.clear();
        class_token_ids.clear();
        attrs.clear();
        text_arena.clear();
    }

    [[nodiscard]] std::string_view text_view(const FlatNode &n) const noexcept {
        if (n.text_len == 0) {
            return {};
        }
        return std::string_view(text_arena.data() + n.text_offset, n.text_len);
    }

    [[nodiscard]] std::string_view attr_value_view(const FlatAttr &a) const noexcept {
        if (a.value_len == 0) {
            return {};
        }
        return std::string_view(text_arena.data() + a.value_offset, a.value_len);
    }
};

struct IngestScratch {
    struct Frame {
        lxq::NativeNodePtr node = nullptr;
        uint32_t parent_idx = EIDOS_NO_NODE;
        uint16_t depth = 0;
    };
    std::vector<Frame> stack;
    std::vector<uint32_t> last_child_per_node;
    std::string attr_scratch;
};

/// Single-pass iterative pre-order ingestion from an lxml2-query Document into FlatDom,
/// reusing caller-provided scratch buffers to avoid per-call heap allocations.
[[nodiscard]] bool ingest_document(const Document &doc, StringInterner &interner,
                                   FlatDom &out, IngestScratch &scratch);

/// Single-pass iterative pre-order ingestion from an lxml2-query Document into FlatDom.
[[nodiscard]] bool ingest_document(const Document &doc, StringInterner &interner, FlatDom &out);

/// Collects normalized concatenated text inside a FlatNode's subtree.
[[nodiscard]] std::string collect_subtree_text(const FlatDom &dom, uint32_t node_idx);

} // namespace eidos
