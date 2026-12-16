#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct CoreWebPack {
    static constexpr std::string_view id = "core_web";
    static constexpr uint32_t bit = 1u << 2;

    static constexpr std::array<std::string_view, 12> kGenericClasses = {
        "card", "item", "row", "col", "wrapper", "container", "box", "inner",
        "list", "entry", "post", "product"
    };

    static constexpr std::array<std::string_view, 11> kNonSemanticClassPrefixes = {
        "gtm", "ga-", "ga_", "track", "js-", "tooltiptrig", "trigger", "dropdown",
        "is-", "has-", "clearfix"
    };

    static constexpr std::array<std::string_view, 4> kNonSemanticExactClasses = {
        "logged-out", "logged-in", "notpremium", "displaynone"
    };

    static constexpr std::array<std::string_view, 7> kTransientStateClasses = {
        "logged-out", "logged-in", "active", "open", "loading", "clearfix", "notpremium"
    };

    static constexpr std::array<std::string_view, 3> kTransientStateClassPrefixes = {
        "is-", "has-", "js-"
    };

    static constexpr std::array<std::string_view, 2> kTransientStateClassSubstrings = {
        "modal", "blurred"
    };

    static constexpr std::array<std::string_view, 30> kCssShortSemanticTokens = {
        "row", "col", "btn", "nav", "box", "img", "hdr", "ftr",
        "tag", "tab", "bar", "top", "sub", "cta", "ico", "svg",
        "msg", "err", "ok", "id", "ui", "hd", "bd", "ft",
        "h1", "h2", "h3", "h4", "h5", "h6"
    };

    static constexpr std::array<std::string_view, 8> kCssSemanticPrefixes = {
        "btn", "nav", "icon", "card", "modal", "header", "footer", "sidebar"
    };

    static constexpr std::array<std::string_view, 7> kPlumbingExactAttrs = {
        "id", "class", "style", "tabindex", "role", "aria-hidden", "data-poster"
    };

    static constexpr std::array<std::string_view, 15> kAnalyticsAttrPrefixes = {
        "data-gtm", "data-ga", "data-analytics", "data-track",
        "data-token", "data-entity", "data-label", "data-related",
        "data-action", "data-event", "data-click", "data-impression",
        "data-log", "gtm_", "ga_"
    };

    static constexpr ToolkitPack descriptor() noexcept {
        return ToolkitPack{
            .id = id,
            .bit = bit,
            .generic_classes = kGenericClasses,
            .non_semantic_class_prefixes = kNonSemanticClassPrefixes,
            .non_semantic_exact_classes = kNonSemanticExactClasses,
            .transient_state_classes = kTransientStateClasses,
            .transient_state_class_prefixes = kTransientStateClassPrefixes,
            .transient_state_class_substrings = kTransientStateClassSubstrings,
            .css_short_semantic_tokens = kCssShortSemanticTokens,
            .css_semantic_prefixes = kCssSemanticPrefixes,
            .analytics_attr_prefixes = kAnalyticsAttrPrefixes,
            .plumbing_exact_attrs = kPlumbingExactAttrs,
        };
    }

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view /*lower_cls*/) noexcept {
        return false;
    }

    static inline bool is_known_hash(std::string_view /*cls*/) noexcept {
        return false;
    }
};

} // namespace eidos::packs
