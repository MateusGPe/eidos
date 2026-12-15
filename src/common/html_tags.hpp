#pragma once

#include <string_view>

namespace eidos::common {

/// Non-content tags whose subtrees are ignored during FlatDOM ingestion and extraction.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_ignored_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 5: return tag == "style";
        case 6: return tag == "script";
        case 8: return tag == "noscript" || tag == "template";
        default: return false;
    }
}

/// HTML void elements that have no closing tag.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_void_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 2: return tag == "br" || tag == "hr";
        case 3: return tag == "img" || tag == "col" || tag == "wbr";
        case 4: return tag == "meta" || tag == "link" || tag == "area" || tag == "base";
        case 5: return tag == "input" || tag == "embed" || tag == "param" || tag == "track";
        case 6: return tag == "source";
        default: return false;
    }
}

/// Tags whose subtrees are pruned during HTML distillation.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_pruned_subtree_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 3: return tag == "svg";
        case 4: return tag == "head" || tag == "meta" || tag == "link" || tag == "path";
        case 5: return tag == "style";
        case 6: return tag == "script" || tag == "iframe";
        case 8: return tag == "noscript" || tag == "template";
        default: return false;
    }
}

/// HTML heading tags (`h1`-`h6`).
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_heading_tag(std::string_view tag) noexcept {
    return tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6';
}

/// Leaf/inline or heading tags that should step up one parent when anchoring tight matches.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_leaf_or_heading_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 1: return tag[0] == 'p' || tag[0] == 'a';
        case 2: return is_heading_tag(tag) || tag == "em";
        case 4: return tag == "span" || tag == "time";
        case 6: return tag == "strong";
        default: return false;
    }
}

/// Page navigation/chrome ancestor tags penalized during MDR clustering.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_nav_chrome_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 3: return tag == "nav";
        case 4: return tag == "head";
        case 5: return tag == "aside";
        case 6: return tag == "header" || tag == "footer";
        default: return false;
    }
}

/// Page chrome tags filtered during non-content node checks when preserve_page_chrome is false.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_page_chrome_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 3: return tag == "nav" || tag == "svg";
        case 4: return tag == "head";
        case 6: return tag == "footer" || tag == "header";
        default: return false;
    }
}

/// HTML table section wrapper tags that require an enclosing `<table>` in emitted templates.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_table_section_tag(std::string_view tag) noexcept {
    return tag.size() == 5 &&
           (tag == "tbody" || tag == "thead" || tag == "tfoot");
}

/// Media and link tags counted as richness signals during MDR clustering.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_media_or_link_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 1: return tag[0] == 'a';
        case 3: return tag == "img";
        case 5: return tag == "video";
        case 7: return tag == "picture";
        default: return false;
    }
}

/// High-salience semantic/content tags weighted higher during weighted STM alignment.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_stm_high_weight_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 1: return tag[0] == 'a';
        case 2: return is_heading_tag(tag) || tag == "em";
        case 3: return tag == "img";
        case 4: return tag == "time" || tag == "data";
        case 5: return tag == "price";
        case 6: return tag == "strong";
        default: return false;
    }
}

/// Generic wrapper tags weighted lower during weighted STM alignment and slot unwrapping.
/// Assumes `tag` is already lowercased.
[[nodiscard]] static inline constexpr bool is_stm_low_weight_tag(std::string_view tag) noexcept {
    switch (tag.size()) {
        case 3: return tag == "div";
        case 4: return tag == "span";
        default: return false;
    }
}

} // namespace eidos::common
