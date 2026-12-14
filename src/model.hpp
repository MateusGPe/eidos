#pragma once

#include "aligner_stm.hpp"
#ifdef EIDOS_HAS_CSS_SIGNATURES
#include "eidos_css.hpp"
#endif

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace eidos {

struct AnchorStep {
    std::string tag_name;
    std::vector<std::string> required_classes;
    std::string required_id;
    int32_t sibling_index_fallback = -1;
};

struct LandmarkAnchor {
    bool valid = false;
    std::string tag_name;
    std::string required_id;
    std::string attr_name;
    std::string attr_value;
    std::string text;
    uint32_t lca_up_steps = 0;
    std::vector<std::string> down_tags;
};

struct ContainerSpec {
    std::string tag_name;
    std::vector<std::string> static_classes;
    std::vector<std::pair<std::string, std::string>> static_attrs;
    std::vector<AnchorStep> anchor_path;
    LandmarkAnchor landmark;
};

struct ModelBaseline {
    uint64_t centroid_simhash = 0;
    uint32_t train_doc_count = 0;
    uint32_t train_record_count_min = 0;
    uint32_t train_record_count_max = 0;
    uint32_t train_record_count_total = 0;
    bool has_baseline = false;
};

struct ModelMetadata {
    std::string version_hash;
    std::string parent_version;
    std::vector<std::pair<std::string, std::string>> slot_aliases;
};

struct CompiledModel {
    float similarity_threshold = 0.65f;
    uint8_t simhash_max_hamming = 12;
    bool ignore_hashed_classes = true;
    float min_slot_entropy = 0.05f;
    bool enable_wrapper_contraction = true;
    bool enable_weighted_stm = true;
    bool enable_landmark_anchoring = true;

    uint32_t stride = 1;
    bool is_doc_root_fallback = false;
    std::string region_name;
    ContainerSpec container;
    SchemaNode record_schema;
    std::vector<SlotMetrics> slots;
    ModelBaseline baseline;
    ModelMetadata metadata;
    std::vector<CompiledModel> regions;
    bool enable_css_canonicalization = false;
    bool enable_iterative_full_page = false;
#ifdef EIDOS_HAS_CSS_SIGNATURES
    css::CssAnalyzeConfig css_config;
    css::CssSignatureStore css_store;
#endif
};

} // namespace eidos

struct eidos_model {
    std::unique_ptr<eidos::CompiledModel> compiled;
};
