#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct TailwindPack {
    static constexpr std::string_view id = "tailwind";
    static constexpr uint32_t bit = 1u << 0;

    static constexpr std::array<std::string_view, 10> kGenericClasses = {
        "flex", "grid", "block", "inline",
        "rounded", "shadow", "border",
        "relative", "absolute", "hidden"
    };

    static constexpr std::array<std::string_view, 18> kUtilityClassPrefixes = {
        "p-", "px-", "py-", "pt-", "pb-", "pl-", "pr-",
        "m-", "mx-", "my-", "mt-", "mb-", "ml-", "mr-",
        "w-", "h-", "gap-", "bg-"
    };

    static constexpr std::array<std::string_view, 23> kCssSemanticPrefixes = {
        "grid", "flex", "text-", "bg-", "border-",
        "p-", "px-", "py-", "pt-", "pb-", "pl-", "pr-",
        "m-", "mx-", "my-", "mt-", "mb-", "ml-", "mr-",
        "w-", "h-", "col-", "row"
    };

    static constexpr ToolkitPack descriptor() noexcept {
        return ToolkitPack{
            .id = id,
            .bit = bit,
            .generic_classes = kGenericClasses,
            .utility_class_prefixes = kUtilityClassPrefixes,
            .css_semantic_prefixes = kCssSemanticPrefixes,
        };
    }

    /// Strips leading Tailwind variant modifiers (e.g., "hover:", "sm:", "dark:")
    /// outside brackets, and leading "!" important flag.
    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        size_t last_colon = std::string_view::npos;
        int bracket_depth = 0;
        for (size_t i = 0; i < cls.size(); ++i) {
            if (cls[i] == '[') {
                ++bracket_depth;
            } else if (cls[i] == ']' && bracket_depth > 0) {
                --bracket_depth;
            } else if (cls[i] == ':' && bracket_depth == 0) {
                last_colon = i;
            }
        }
        if (last_colon != std::string_view::npos && last_colon + 1 < cls.size()) {
            cls = cls.substr(last_colon + 1);
        }
        if (!cls.empty() && cls[0] == '!') {
            cls.remove_prefix(1);
        }
        return cls;
    }

    /// Matches Tailwind utility classes such as text-{xs,sm,base,lg,xl,2xl,3xl,center,left,right},
    /// text-*-*, font-*, items-*, justify-*, flex-*, grid-*, col-*, leading-*, rounded-*, border-*, shadow-*.
    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        if (lower_cls.size() < 5) {
            return false;
        }
        switch (lower_cls.front()) {
            case 't': {
                if (!lower_cls.starts_with("text-")) return false;
                const std::string_view rest = lower_cls.substr(5);
                return rest == "xs" || rest == "sm" || rest == "base" || rest == "lg" ||
                       rest == "xl" || rest == "2xl" || rest == "3xl" || rest == "center" ||
                       rest == "left" || rest == "right" || rest.find('-') != std::string_view::npos;
            }
            case 'f':
                return lower_cls.starts_with("font-") || lower_cls.starts_with("flex-");
            case 'i':
                return lower_cls.starts_with("items-");
            case 'j':
                return lower_cls.starts_with("justify-");
            case 'g':
                return lower_cls.starts_with("grid-");
            case 'c':
                return lower_cls.starts_with("col-");
            case 'l':
                return lower_cls.starts_with("leading-");
            case 'r':
                return lower_cls.starts_with("rounded-");
            case 'b':
                return lower_cls.starts_with("border-");
            case 's':
                return lower_cls.starts_with("shadow-");
            default:
                return false;
        }
    }

    /// Matches Tailwind arbitrary value syntax e.g. w-[120px], bg-[#1a2b3c].
    static inline bool is_known_hash(std::string_view cls) noexcept {
        const size_t lbr = cls.find('[');
        const size_t rbr = cls.rfind(']');
        return lbr != std::string_view::npos && rbr != std::string_view::npos && lbr < rbr;
    }
};

} // namespace eidos::packs
