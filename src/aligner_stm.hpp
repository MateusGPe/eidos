#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace eidos {

enum class SlotType : uint8_t {
    TEXT = 0,
    NUMBER = 1,
    CURRENCY = 2,
    URL = 3,
    ISO_DATE = 4,
    CLASS_LIST = 5,
    PHONE = 6,
    EMAIL = 7,
    QUANTITY = 8,
    DURATION = 9,
    BOOLEAN = 10,
    PERCENTAGE = 11,
    IP_ADDRESS = 12,
    UUID = 13,
    GEO_COORDS = 14
};

inline constexpr size_t kSlotTypeCount = 15;

struct SlotMetrics {
    uint32_t slot_id = 0;
    std::string name;
    float coverage = 0.0f;
    float shannon_entropy = 0.0f;
    SlotType inferred_type = SlotType::TEXT;
    bool required = false;
};

struct NodeObservations {
    uint32_t instance_hits = 0;
    std::vector<std::string> observed_texts;
    std::vector<std::vector<uint32_t>> observed_class_sets;
    std::unordered_map<std::string, std::vector<std::string>> observed_attrs;
    std::unordered_map<std::string, uint32_t> attr_presence_counts;
};

struct SchemaNode {
    uint32_t tag_id = 0;
    std::string tag_name;
    std::vector<std::string> static_classes;
    bool has_dynamic_classes = false;
    bool is_optional = false;
    bool is_repeating = false;
    bool is_virtual_record = false;
    bool is_disjunction = false;
    bool unordered_children = false;
    int32_t text_slot_id = -1;
    int32_t class_slot_id = -1;
    std::string static_text;
    std::string text_prefix_strip;
    std::string text_suffix_strip;
    std::vector<std::pair<std::string, std::string>> static_attrs;
    std::vector<std::pair<std::string, int32_t>> dynamic_attrs;
    std::vector<SchemaNode> children;
    std::vector<SchemaNode> variants;
    std::string region_ref;
    NodeObservations obs;
};

/// Reusable flat scratch buffers for allocation-free STM dynamic programming.
struct StmWorkspace {
    std::vector<int32_t> dp_buf;
    std::vector<uint32_t> child_buf;
    size_t dp_top = 0;
    size_t child_top = 0;

    void reset_cursors() noexcept {
        dp_top = 0;
        child_top = 0;
    }
};

/// Returns true if `node_idx` is a pass-through <div>/<span> with 1 element child,
/// no non-whitespace direct text, and no semantic attributes (id, href, src, itemprop, etc.).
[[nodiscard]] bool is_transparent_wrapper(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner) noexcept;

/// Follows transparent wrapper chains down to the first non-wrapper element (bounded by depth).
[[nodiscard]] uint32_t unwrap_transparent(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner) noexcept;

/// Builds an initial SchemaNode tree from a single FlatDom subtree (without collapsing repeats yet).
[[nodiscard]] SchemaNode build_schema_prototype(
    const FlatDom &dom,
    uint32_t root_idx,
    const StringInterner &interner);

/// Computes hierarchy-safe Simple Tree Matching node count between a SchemaNode and a FlatDom subtree.
[[nodiscard]] int32_t stm_match_score(
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    StmWorkspace &ws);

/// Computes tag/attribute-weighted (or unweighted) STM score between a SchemaNode and a FlatDom subtree.
[[nodiscard]] int32_t stm_match_score(
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    StmWorkspace &ws,
    const StringInterner *interner,
    bool enable_weighted_stm);

struct AlignerConfig {
    bool ignore_hashed_classes = true;
    bool enable_wrapper_contraction = true;
    bool enable_partial_tree_alignment = true;
    bool enable_weighted_stm = true;
    bool enable_apted_alignment = false;
    bool enable_disjunctive_schemas = false;
    bool enable_unordered_sibling_alignment = false;
    uint32_t apted_max_nodes = 512;
    float similarity_threshold = 0.65f;
};

/// Selects the centroid / seed records and aligns all matched records into an expanded SchemaNode AST.
[[nodiscard]] SchemaNode align_records(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &candidate,
    const AlignerConfig &cfg);

[[nodiscard]] inline SchemaNode align_records(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const ContainerCandidate &candidate,
    bool ignore_hashed_classes) {
    AlignerConfig cfg;
    cfg.ignore_hashed_classes = ignore_hashed_classes;
    return align_records(doms, interner, candidate, cfg);
}

} // namespace eidos
