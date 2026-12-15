#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"
#include "model.hpp"

#include <string>

namespace eidos::eval {

/// Renders a standalone HTML debug overlay highlighting container, records, SimHash outliers, and slots.
[[nodiscard]] std::string inspect_dom_html(
    const CompiledModel &model,
    const FlatDom &dom,
    const StringInterner &interner);

} // namespace eidos::eval
