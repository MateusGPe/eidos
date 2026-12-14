#pragma once

#include "aligner_stm.hpp"
#include "interner.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eidos {

struct LabeledSeed {
    std::string slot_name;
    std::vector<std::string> values;
};

struct ClassifierConfig {
    bool ignore_hashed_classes = true;
    float min_slot_entropy = 0.05f;
    std::vector<std::string> wanted_seeds;
    std::vector<LabeledSeed> labeled_seeds;
};

/// Computes normalized Shannon entropy in [0.0, 1.0] over observed string values.
[[nodiscard]] float compute_normalized_entropy(std::span<const std::string> values);

/// Infers semantic SlotType via >= 70% majority vote over non-empty values.
[[nodiscard]] SlotType infer_slot_type(std::span<const std::string> values,
                                        std::string_view attr_name);

/// Returns true if a single value conforms to the expected SlotType.
[[nodiscard]] bool value_matches_slot_type(std::string_view value,
                                           SlotType expected_type,
                                           std::string_view attr_name = "") noexcept;

/// Returns the canonical uppercase string name of a SlotType.
[[nodiscard]] std::string_view slot_type_name(SlotType t) noexcept;

/// Classifies CSS classes, prunes zero-entropy boilerplate, infers types, and assigns unique slot names.
[[nodiscard]] std::vector<SlotMetrics> classify_schema(
    SchemaNode &root,
    const StringInterner &interner,
    const ClassifierConfig &cfg,
    uint32_t total_records,
    std::vector<std::pair<std::string, std::string>> *out_aliases = nullptr);

} // namespace eidos
