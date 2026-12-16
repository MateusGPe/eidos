#pragma once

#include "aligner_stm.hpp"
#include "context/runtime_context.hpp"

#include <string>
#include <string_view>

namespace eidos::eval {

/// Appends a typed/normalized JSON representation of `raw` for `slot_type` to `out`.
/// Falls back to a JSON-escaped raw string if parsing fails or normalization is disabled.
void append_normalized_json_value(
    std::string &out,
    std::string_view raw,
    SlotType slot_type,
    std::string_view base_url = "",
    const CompiledContext *ctx = nullptr);

} // namespace eidos::eval
