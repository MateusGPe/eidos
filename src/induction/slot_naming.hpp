#pragma once

#include "aligner_stm.hpp"

#include <string>
#include <string_view>
#include <unordered_set>

namespace eidos::induction {

[[nodiscard]] std::string_view trim_ascii(std::string_view s) noexcept;

[[nodiscard]] std::string sanitize_identifier(std::string_view raw);

[[nodiscard]] std::string semantic_base_name(
    const SchemaNode &node,
    const SchemaNode *parent,
    SlotType inferred_type);

[[nodiscard]] std::string allocate_unique_name(
    std::string base,
    std::unordered_set<std::string> &used);

} // namespace eidos::induction
