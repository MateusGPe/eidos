#pragma once

#include "eidos.h"
#include "model.hpp"

#include <string>

namespace eidos {

/// Serializes an aligned CompiledModel into a Jinja2 or Mustache HTML template.
[[nodiscard]] std::string emit_template(
    const CompiledModel &model,
    eidos_template_dialect_t dialect);

} // namespace eidos
