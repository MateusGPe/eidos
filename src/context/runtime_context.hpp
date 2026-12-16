#pragma once

#include "aligner_stm.hpp"
#include "common/filter_matcher.hpp"
#include "common/portability.hpp"
#include "context/fast_sets.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

struct eidos_context;

namespace eidos {

struct RuntimeContextData {
    // Active built-in toolkit & language pack IDs
    std::vector<std::string> toolkits;
    std::vector<std::string> languages;

    // Currency & type inference
    std::vector<std::string> currency_prefixes;
    float type_inference_min_ratio = 0.70f;

    // Language / domain semantic cues
    std::vector<std::string> purchase_cues;
    std::vector<std::string> purchase_cue_regexes;
    std::vector<std::string> non_price_number_exclusions;
    std::vector<std::string> non_price_number_exclusion_regexes;

    // Slot naming & tag/type defaults
    std::vector<std::string> generic_classes;
    std::vector<std::string> utility_class_prefixes;
    std::vector<std::string> non_semantic_class_prefixes;
    std::vector<std::string> non_semantic_exact_classes;
    std::vector<std::string> non_semantic_class_regexes;
    std::unordered_map<std::string, std::string> tag_slot_names;
    std::unordered_map<std::string, std::string> type_slot_names;
    std::string default_slot_name = "slot";

    // Analytics & plumbing attributes
    std::vector<std::string> plumbing_exact_attrs;
    std::vector<std::string> analytics_attr_prefixes;
    std::vector<std::string> analytics_attr_regexes;

    // Transient state & hashed class filters
    std::vector<std::string> transient_state_classes;
    std::vector<std::string> transient_state_class_prefixes;
    std::vector<std::string> transient_state_class_substrings;
    std::vector<std::string> transient_state_class_regexes;
    std::vector<std::string> hashed_class_regexes;

    // Extensible SlotType pattern regexes (keyed by SlotType name, e.g. "CURRENCY")
    std::unordered_map<std::string, std::vector<std::string>> type_pattern_regexes;

    // CSS class classifier heuristics
    std::vector<std::string> css_short_semantic_tokens;
    std::vector<std::string> css_semantic_prefixes;
    std::vector<std::string> css_hash_prefixes;
    std::vector<std::string> css_semantic_bigrams;
    float css_obfuscation_threshold = 0.70f;
    uint32_t css_min_hash_length = 5;
    uint32_t css_max_utility_length = 4;

    void apply_toolkit_packs();
    void apply_language_packs();

    [[nodiscard]] static RuntimeContextData defaults();
};

/// Immutable, cache-friendly compiled snapshot of RuntimeContextData.
/// All string_views point into `arena`, which is never mutated after compile().
struct CompiledContext {
    std::string arena;

    uint32_t toolkit_mask = 0;

    std::vector<std::string_view> currency_prefixes;
    SortedExactSet currency_prefixes_set;
    float type_inference_min_ratio = 0.70f;

    std::vector<std::string_view> purchase_cues;
    std::vector<std::string_view> non_price_number_exclusions;

    std::vector<std::string_view> generic_classes;
    SortedExactSet generic_classes_set;
    std::vector<std::string_view> utility_class_prefixes;
    BucketedPrefixSet utility_class_prefixes_set;
    std::vector<std::string_view> non_semantic_class_prefixes;
    std::vector<std::string_view> non_semantic_exact_classes;
    std::vector<std::pair<std::string_view, std::string_view>> tag_slot_names;
    std::array<std::string_view, 6> type_slot_names{};
    std::string_view default_slot_name;

    std::vector<std::string_view> plumbing_exact_attrs;
    SortedExactSet plumbing_exact_attrs_set;
    std::vector<std::string_view> analytics_attr_prefixes;
    BucketedPrefixSet analytics_attr_prefixes_set;

    std::vector<std::string_view> css_short_semantic_tokens;
    SortedExactSet css_short_semantic_tokens_set;
    std::vector<std::string_view> css_semantic_prefixes;
    BucketedSemanticPrefixSet css_semantic_prefixes_set;
    std::vector<std::string_view> css_hash_prefixes;
    std::array<uint32_t, 26> css_bigram_mask{};
    float css_obfuscation_threshold = 0.70f;
    uint32_t css_min_hash_length = 5;
    uint32_t css_max_utility_length = 4;

    // Compiled Aho-Corasick + RE2 filter matchers
    common::FilterMatcher purchase_cue_matcher;
    common::FilterMatcher non_price_exclusion_matcher;
    common::FilterMatcher non_semantic_class_matcher;
    common::FilterMatcher analytics_attr_matcher;
    common::FilterMatcher transient_class_matcher;
    common::FilterMatcher hashed_class_matcher;
    std::array<common::FilterMatcher, 6> type_pattern_matchers;

    [[nodiscard]] static std::shared_ptr<const CompiledContext> compile(
        const RuntimeContextData &data);

    // Shared DRY lookup helpers
    [[nodiscard]] static bool has_exact(
        std::span<const std::string_view> list, std::string_view val) noexcept;
    [[nodiscard]] static bool has_prefix(
        std::span<const std::string_view> list, std::string_view val) noexcept;
    [[nodiscard]] static bool has_semantic_prefix(
        std::span<const std::string_view> list, std::string_view token) noexcept;

    [[nodiscard]] std::string_view lookup_tag_slot(std::string_view tag) const noexcept;
    [[nodiscard]] std::string_view lookup_type_slot(SlotType t) const noexcept;
    [[nodiscard]] bool is_common_bigram(char a, char b) const noexcept;
};

class RuntimeContext {
public:
    RuntimeContext();

    [[nodiscard]] std::shared_ptr<const CompiledContext> snapshot() const noexcept;

    void reset();
    [[nodiscard]] bool load_json(std::string_view json, bool merge);
    [[nodiscard]] std::string save_json() const;

    [[nodiscard]] bool set_list(std::string_view key, std::span<const std::string> items);
    [[nodiscard]] bool add_list_item(std::string_view key, std::string item);
    [[nodiscard]] bool set_map_entry(std::string_view map_key, std::string key, std::string val);
    [[nodiscard]] bool set_float(std::string_view key, float val);
    [[nodiscard]] bool set_uint(std::string_view key, uint32_t val);

    [[nodiscard]] static RuntimeContext &global();
    [[nodiscard]] static const CompiledContext &default_snapshot();
    [[nodiscard]] static std::shared_ptr<const CompiledContext> resolve(
        const eidos_context *ctx) noexcept;

private:
    void rebuild_locked();

    mutable std::mutex mu_;
    RuntimeContextData data_;
    AtomicSharedPtr<const CompiledContext> snapshot_;
};

} // namespace eidos

struct eidos_context {
    eidos::RuntimeContext impl;
};
