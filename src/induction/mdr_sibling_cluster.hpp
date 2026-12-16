#pragma once

#include "mdr_cluster.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace eidos::detail {

struct ParentMatch {
    size_t doc_idx = 0;
    uint32_t container_idx = EIDOS_NO_NODE;
    uint32_t stride = 1;
    std::vector<RecordInstance> instances;
    double richness = 0.0;
    bool inside_nav_chrome = false;
    std::string group_key;
};

[[nodiscard]] double compute_record_richness(
    const FlatDom &dom,
    const RecordInstance &inst,
    const StringInterner &interner) noexcept;

[[nodiscard]] bool has_nav_chrome_ancestor(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner) noexcept;

[[nodiscard]] std::string build_container_group_key(
    const FlatDom &dom,
    uint32_t container_idx,
    std::span<const uint32_t> first_record_roots,
    const StringInterner &interner,
    bool ignore_hashed);

[[nodiscard]] uint32_t find_body_or_root(
    const FlatDom &dom,
    const StringInterner &interner) noexcept;

[[nodiscard]] size_t count_seed_matches(
    const std::vector<FlatDom> &doms,
    const std::vector<RecordInstance> &instances,
    const std::vector<std::string> &seeds);

[[nodiscard]] std::optional<ParentMatch> analyze_parent_node(
    size_t doc_idx,
    const FlatDom &dom,
    uint32_t parent_idx,
    const StringInterner &interner,
    std::span<const uint8_t> token_is_hashed,
    const MdrConfig &cfg);

} // namespace eidos::detail
