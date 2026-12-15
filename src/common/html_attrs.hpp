#pragma once

#include <string_view>

namespace eidos::common {

/// Semantic/identifying attributes that prevent unwrapping a wrapper element and
/// are recorded during schema alignment. Assumes `name` is already lowercased.
[[nodiscard]] static inline constexpr bool is_semantic_attr_name(std::string_view name) noexcept {
    switch (name.size()) {
        case 2: return name == "id";
        case 3: return name == "src";
        case 4: return name == "href" || name == "role" || name == "name";
        case 7: return name == "content";
        case 8: return name == "itemprop" || name == "datetime";
        case 10: return name == "aria-label";
        case 11: return name == "data-testid";
        default: return false;
    }
}

/// Content-bearing attributes that grant a weight bonus during STM alignment.
/// Assumes `name` is already lowercased.
[[nodiscard]] static inline constexpr bool is_stm_weight_attr(std::string_view name) noexcept {
    switch (name.size()) {
        case 3: return name == "src";
        case 4: return name == "href";
        case 8: return name == "itemprop" || name == "datetime";
        default: return false;
    }
}

/// HTML attributes whose values are URLs or URL lists.
/// Assumes `name` is already lowercased.
[[nodiscard]] static inline constexpr bool is_url_attr(std::string_view name) noexcept {
    switch (name.size()) {
        case 3: return name == "src";
        case 4: return name == "href";
        case 6: return name == "srcset" || name == "action";
        default: return false;
    }
}

/// Attributes preserved during HTML distillation when non-empty (plus short `data-*` attributes).
/// Assumes `name` is already lowercased.
[[nodiscard]] static inline constexpr bool is_distill_kept_attr(
    std::string_view name,
    std::string_view val) noexcept {
    if (val.empty()) {
        return false;
    }
    if (name.starts_with("data-")) {
        return val.size() <= 64;
    }
    switch (name.size()) {
        case 2: return name == "id";
        case 3: return name == "src" || name == "alt";
        case 4: return name == "href" || name == "name" || name == "role";
        case 5: return name == "title";
        case 8: return name == "datetime" || name == "itemprop";
        case 10: return name == "aria-label";
        default: return false;
    }
}

} // namespace eidos::common
