#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace eidos {

enum class FitMode {
    AUTO = 0,
    LIST = 1,
    PAGE = 2,
    HYBRID = 3
};

struct MdrConfig {
    float similarity_threshold = 0.65f;
    uint8_t simhash_max_hamming = 12;
    bool ignore_hashed_classes = true;
    std::vector<std::string> wanted_seeds;
    bool enable_dbscan_clustering = true;
    bool enable_minhash_lsh = true;
    bool enable_sais_suffix_array = false;
    bool enable_hdbscan_clustering = false;
    bool enable_cetd_boilerplate_removal = false;
    FitMode fit_mode = FitMode::AUTO;
    bool allow_nav_chrome_containers = false;
};

struct RecordInstance {
    size_t doc_idx = 0;
    uint32_t container_idx = EIDOS_NO_NODE;
    std::vector<uint32_t> root_node_indices;
};

struct ContainerCandidate {
    uint32_t stride = 1;
    std::vector<RecordInstance> instances;
    double score = 0.0;
    bool is_doc_root_fallback = false;
    std::vector<uint32_t> container_node_per_doc;
};

/// Clusters items by 64-bit SimHash Hamming distance using DBSCAN (returns cluster ID per item, -1 = noise).
[[nodiscard]] std::vector<int32_t> dbscan_simhash_clusters(
    std::span<const uint64_t> simhashes,
    uint8_t eps,
    size_t min_pts);

/// Clusters items by 64-bit SimHash Hamming distance using HDBSCAN (returns cluster ID per item, -1 = noise).
[[nodiscard]] std::vector<int32_t> hdbscan_simhash_clusters(
    std::span<const uint64_t> simhashes,
    size_t min_cluster_size);

/// Builds a Suffix Array over a uint32_t symbol stream in O(M log M).
[[nodiscard]] std::vector<uint32_t> build_suffix_array(std::span<const uint32_t> seq);

/// Builds a Suffix Array over a uint32_t symbol stream in O(M) using SA-IS.
[[nodiscard]] std::vector<uint32_t> build_suffix_array_sais(std::span<const uint32_t> seq);

/// Builds Kasai's LCP array in O(M) given the sequence and its Suffix Array.
[[nodiscard]] std::vector<uint32_t> build_lcp_array(std::span<const uint32_t> seq,
                                                    std::span<const uint32_t> sa);

/// Discovers the top-K highest-scoring repeating record containers (sorted by score descending).
[[nodiscard]] std::vector<ContainerCandidate> discover_top_candidates(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const MdrConfig &cfg,
    size_t max_candidates);

/// Discovers the highest-scoring repeating record container (or multi-doc root fallback).
[[nodiscard]] std::optional<ContainerCandidate> discover_records(
    const std::vector<FlatDom> &doms,
    const StringInterner &interner,
    const MdrConfig &cfg);

} // namespace eidos
