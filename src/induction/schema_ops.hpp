#pragma once

#include "aligner_stm.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace eidos::induction {

[[nodiscard]] std::vector<uint32_t> collect_stable_classes(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed);

[[nodiscard]] bool nodes_can_align(
    const SchemaNode &s,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed,
    int32_t &out_overlap);

void record_observations(
    SchemaNode &s,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool ignore_hashed);

[[nodiscard]] bool is_semantic_attr_name(std::string_view name) noexcept;

[[nodiscard]] bool is_ascii_blank_sv(std::string_view s) noexcept;

[[nodiscard]] uint32_t maybe_unwrap(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool enable_unwrap) noexcept;

[[nodiscard]] SchemaNode build_prototype_recursive(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    bool is_optional,
    bool enable_unwrap = false);

[[nodiscard]] bool prototype_children_compatible(
    const SchemaNode &a,
    const SchemaNode &b);

} // namespace eidos::induction
