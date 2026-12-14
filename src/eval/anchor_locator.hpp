#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"
#include "model.hpp"

#include <cstdint>
#include <string_view>

namespace eidos::eval {

struct ContainerLocateResult {
    uint32_t container_idx = EIDOS_NO_NODE;
    bool matched_via_anchor = false;
    int32_t broken_anchor_step = -1;
    uint32_t anchor_step_count = 0;
};

[[nodiscard]] std::string_view find_attr_value(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    std::string_view attr_name) noexcept;

[[nodiscard]] bool has_attr(
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner,
    std::string_view attr_name) noexcept;

[[nodiscard]] bool node_matches_schema_anchor(
    const SchemaNode &schema,
    const FlatDom &dom,
    uint32_t node_idx,
    const StringInterner &interner);

[[nodiscard]] ContainerLocateResult locate_container_detailed(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner);

} // namespace eidos::eval
