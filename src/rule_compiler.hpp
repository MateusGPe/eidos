#pragma once

#include "model.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace eidos {

/// Computes a deterministic 16-char lowercase hex version hash over canonical model fields.
[[nodiscard]] std::string compute_model_version_hash(const CompiledModel &model);

/// Serializes a CompiledModel losslessly into versioned JSON.
[[nodiscard]] std::string save_rules_json(const CompiledModel &model);

/// Deserializes and validates a CompiledModel from JSON; returns nullptr on invalid input.
[[nodiscard]] std::unique_ptr<CompiledModel> load_rules_json(std::string_view rules_json);

/// Returns an immutable clone of model with renamed slots, aliases, and required flags; nullptr on invalid input.
[[nodiscard]] std::unique_ptr<CompiledModel> bind_slots(
    const CompiledModel &model,
    std::string_view mapping_json);

/// Exports the induced schema as a valid, directly runnable xsel2 DSL pipeline.
[[nodiscard]] std::string export_xsel2_spec(const CompiledModel &model);

} // namespace eidos
