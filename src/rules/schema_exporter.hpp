#pragma once

#include "model.hpp"

#include <cstdint>
#include <string>

namespace eidos::rules {

enum class SchemaExportFormat : uint8_t {
    JSON_SCHEMA = 0,
    PYDANTIC    = 1,
    TYPESCRIPT  = 2
};

/// Compiles a CompiledModel into a deterministic JSON Schema, Pydantic v2 BaseModel, or TypeScript interface.
[[nodiscard]] std::string export_model_schema(
    const CompiledModel &model,
    SchemaExportFormat format);

} // namespace eidos::rules
