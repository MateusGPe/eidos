#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace eidos::css_heuristics {

struct ClassificationResult {
    float score = 0.0f;          // 0.0 (semantic) -> 1.0 (obfuscated)
    bool is_obfuscated = false;  // score >= threshold
    const char *reason = "semantic";
};

struct ClassifierConfig {
    float obfuscation_threshold = 0.70f;
    size_t min_hash_length = 5;
    size_t max_utility_length = 4; // Short tokens like "p-4", "flex", "btn"
    bool detect_minified = false;
    bool stylesheet_looks_minified = false;
};

[[nodiscard]] bool is_common_short_semantic(std::string_view token) noexcept;

[[nodiscard]] ClassificationResult classify_class_name(
    std::string_view cls,
    const ClassifierConfig &cfg = {},
    uint32_t dom_occurrence_count = 0) noexcept;

} // namespace eidos::css_heuristics
