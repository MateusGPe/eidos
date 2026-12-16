#pragma once

#include <array>
#include <string_view>

namespace eidos::packs {

struct BulmaFramework {
    static constexpr std::array<std::string_view, 22> kGenericClasses = {
        "container", "section", "columns", "column",
        "level", "level-left", "level-right", "level-item",
        "media", "media-left", "media-content", "media-right",
        "tile", "box", "block", "content",
        "card", "card-content", "card-header", "card-footer",
        "fixed-grid", "cell"
    };

    static constexpr std::array<std::string_view, 23> kUtilityClassPrefixes = {
        "is-size-", "is-flex-", "is-justify-content-", "is-align-items-",
        "is-align-content-", "is-align-self-", "is-offset-",
        "has-text-", "has-background-",
        "m-", "mt-", "mr-", "mb-", "ml-", "mx-", "my-",
        "p-", "pt-", "pr-", "pb-", "pl-", "px-", "py-"
    };

    static constexpr std::array<std::string_view, 10> kTransientStateClasses = {
        "is-active", "is-loading", "is-hovered", "is-focused",
        "is-selected", "is-hidden", "is-invisible", "is-sr-only",
        "is-clipped", "is-disabled"
    };

    static constexpr std::array<std::string_view, 8> kCssSemanticPrefixes = {
        "is-", "has-", "column", "level", "media", "navbar", "hero", "tile"
    };

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        if (lower_cls.starts_with("has-text-") || lower_cls.starts_with("has-background-")) {
            return true;
        }
        if (lower_cls.starts_with("is-")) {
            const std::string_view rest = lower_cls.substr(3);
            if (rest.empty()) {
                return false;
            }
            if (rest.starts_with("size-") || rest.starts_with("flex") ||
                rest.starts_with("justify-content-") || rest.starts_with("align-") ||
                rest.starts_with("offset-") || rest.starts_with("one-") ||
                rest.starts_with("two-") || rest.starts_with("three-") ||
                rest.starts_with("four-") || rest.starts_with("full")) {
                return true;
            }
            if (rest == "half" || rest == "narrow" || rest == "block" ||
                rest == "inline" || rest == "multiline" || rest == "centered" ||
                rest == "vcentered" || rest == "mobile" || rest == "tablet" ||
                rest == "desktop" || rest == "widescreen" || rest == "fullhd") {
                return true;
            }
            // Column widths: is-1 .. is-12
            if (rest.size() == 1 && rest[0] >= '1' && rest[0] <= '9') {
                return true;
            }
            if (rest.size() == 2 && rest[0] == '1' && rest[1] >= '0' && rest[1] <= '2') {
                return true;
            }
        }
        return false;
    }

    static inline bool is_known_hash(std::string_view) noexcept {
        return false;
    }
};

} // namespace eidos::packs
