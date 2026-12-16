#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <utility>

namespace eidos::packs {

/// Non-owning, constexpr-friendly descriptor for a CSS toolkit / framework pack.
struct ToolkitPack {
    std::string_view id;
    uint32_t bit = 0;

    std::span<const std::string_view> generic_classes{};
    std::span<const std::string_view> utility_class_prefixes{};
    std::span<const std::string_view> non_semantic_class_prefixes{};
    std::span<const std::string_view> non_semantic_exact_classes{};
    std::span<const std::string_view> transient_state_classes{};
    std::span<const std::string_view> transient_state_class_prefixes{};
    std::span<const std::string_view> transient_state_class_substrings{};
    std::span<const std::string_view> css_short_semantic_tokens{};
    std::span<const std::string_view> css_semantic_prefixes{};
    std::span<const std::string_view> css_hash_prefixes{};
    std::span<const std::string_view> analytics_attr_prefixes{};
    std::span<const std::string_view> plumbing_exact_attrs{};
};

/// Non-owning, constexpr-friendly descriptor for a natural-language / locale pack.
struct LanguagePack {
    std::string_view id;
    uint32_t bit = 0;

    std::span<const std::string_view> currency_prefixes{};
    std::span<const std::string_view> purchase_cues{};
    std::span<const std::string_view> non_price_number_exclusions{};
    std::span<const std::pair<std::string_view, std::string_view>> tag_slot_names{};
    std::span<const std::pair<std::string_view, std::string_view>> type_slot_names{};
    std::string_view default_slot_name{};
    std::span<const std::string_view> css_semantic_bigrams{};
};

} // namespace eidos::packs
