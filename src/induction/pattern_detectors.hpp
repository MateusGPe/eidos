#pragma once

#include "context/runtime_context.hpp"

#include <string_view>

namespace eidos::induction {

using BuiltinPatternFn = bool (*)(
    std::string_view trimmed_val,
    std::string_view attr_name,
    const CompiledContext &ctx) noexcept;

struct PatternDetectorEntry {
    SlotType type;
    std::string_view name;
    BuiltinPatternFn builtin_fn;
};

/// Returns true if `trimmed_val` matches either the built-in detector for `type`
/// or any RE2 regex configured for `type` in `ctx.type_pattern_matchers`.
[[nodiscard]] bool matches_type_pattern(
    std::string_view trimmed_val,
    SlotType type,
    std::string_view attr_name,
    const CompiledContext &ctx) noexcept;

/// Classifies `raw` into the highest-priority matching SlotType (URL, ISO_DATE,
/// CURRENCY, NUMBER) or SlotType::TEXT if none match.
[[nodiscard]] SlotType classify_value_type(
    std::string_view raw,
    std::string_view attr_name,
    const CompiledContext &ctx) noexcept;

} // namespace eidos::induction
