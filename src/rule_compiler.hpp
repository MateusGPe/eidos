#pragma once

#include "model.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace eidos {

/// Serializes a CompiledModel losslessly into versioned JSON.
[[nodiscard]] std::string save_rules_json(const CompiledModel &model);

/// Deserializes and validates a CompiledModel from JSON; returns nullptr on invalid input.
[[nodiscard]] std::unique_ptr<CompiledModel> load_rules_json(std::string_view rules_json);

/// Exports the induced schema as a valid, directly runnable xsel2 DSL pipeline.
[[nodiscard]] std::string export_xsel2_spec(const CompiledModel &model);

} // namespace eidos
