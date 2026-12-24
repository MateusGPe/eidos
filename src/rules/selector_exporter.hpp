#pragma once

#include "model.hpp"

#include <string>

namespace eidos::rules {

enum class SelectorExportFormat {
    JSON = 0,
    TEXT = 1
};

struct SelectorExportOptions {
    SelectorExportFormat format = SelectorExportFormat::JSON;
    bool include_xpath = false;
};

/// Exports stable CSS classes, canonical CSS group IDs, and recommended CSS/XPath
/// selectors for container, record, and every slot across all model regions.
[[nodiscard]] std::string export_model_selectors(
    const CompiledModel &model,
    const SelectorExportOptions &opts = {});

} // namespace eidos::rules
