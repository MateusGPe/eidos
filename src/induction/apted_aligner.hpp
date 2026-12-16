#pragma once

#include "aligner_stm.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <cstdint>
#include <vector>

namespace eidos {

/// Result of bounded AP-TED / Zhang-Shasha tree edit distance and optimal node mapping.
struct AptedMappingResult {
    bool executed = false;       ///< False if either tree exceeded `max_nodes` or was empty.
    int32_t edit_distance = 0;
    /// Maps each FlatDom subtree node (by `dom_node_idx` via `dom_nodes` parallel array)
    /// to a `SchemaNode*` in `schema_root`, or `nullptr` if unmapped (inserted node).
    std::vector<uint32_t> dom_node_indices;
    std::vector<SchemaNode *> mapped_schema_nodes;
};

/// Computes optimal cross-depth tree edit mapping between `schema_root` and `dom` subtree
/// rooted at `dom_root_idx`, bounded by `max_nodes`.
/// Populates `out` with the node-to-node alignment across arbitrary wrapper depths.
[[nodiscard]] bool compute_apted_mapping(
    SchemaNode &schema_root,
    const FlatDom &dom,
    uint32_t dom_root_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes,
    bool enable_wrapper_contraction,
    uint32_t max_nodes,
    AptedMappingResult &out);

/// Applies an `AptedMappingResult` to record observations on mapped `SchemaNode`s
/// and splice any unmapped `dom` subtrees into their nearest mapped ancestor's `SchemaNode`
/// (marking intermediate wrappers as `is_optional = true`).
void apply_apted_mapping_to_schema(
    SchemaNode &schema_root,
    const FlatDom &dom,
    uint32_t dom_root_idx,
    const StringInterner &interner,
    bool ignore_hashed_classes,
    bool enable_wrapper_contraction,
    const AptedMappingResult &mapping);

} // namespace eidos
