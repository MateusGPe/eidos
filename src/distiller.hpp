#pragma once

#include "flat_dom.hpp"
#include "interner.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace eidos {

enum class DistillFormat : uint8_t {
    HTML = 0,
    JSON = 1,
    OVERLAY_HTML = 2
};

struct DistillConfig {
    uint32_t top_k_containers = 3;
    uint32_t max_instances_per_container = 2;
    uint32_t max_text_chars = 120;
    size_t max_output_bytes = 16384;
    bool ignore_hashed_classes = true;
    bool enable_cetd_boilerplate_removal = false;
    DistillFormat format = DistillFormat::HTML;
};

/// Distills a FlatDom into a compact structural HTML or JSON candidate digest.
[[nodiscard]] std::string distill_dom(
    FlatDom &dom,
    const StringInterner &interner,
    const DistillConfig &cfg);

} // namespace eidos
