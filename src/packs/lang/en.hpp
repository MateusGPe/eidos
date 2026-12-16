#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>
#include <utility>

namespace eidos::packs {

struct LangEnPack {
    static constexpr std::string_view id = "en";
    static constexpr uint32_t bit = 1u << 0;

    static constexpr std::array<std::string_view, 6> kPurchaseCues = {
        "buy", "cart", "checkout", "add to bag", "price", "shop"
    };

    static constexpr std::array<std::string_view, 5> kNonPriceNumberExclusions = {
        "rating", "stars", "review", "count", "qty"
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 15> kTagSlotNames = {{
        {"h1", "heading"}, {"h2", "heading"}, {"h3", "heading"},
        {"h4", "heading"}, {"h5", "heading"}, {"h6", "heading"},
        {"a", "link"}, {"img", "image"}, {"time", "date"},
        {"dt", "term"}, {"dd", "detail"}, {"th", "cell"},
        {"td", "cell"}, {"li", "item"}, {"p", "description"}
    }};

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 4> kTypeSlotNames = {{
        {"CURRENCY", "price"},
        {"URL", "url"},
        {"ISO_DATE", "date"},
        {"NUMBER", "number"}
    }};

    static constexpr std::array<std::string_view, 56> kCssSemanticBigrams = {
        "th", "he", "in", "er", "an", "re", "on", "at",
        "en", "nd", "ti", "es", "or", "te", "of", "ed",
        "is", "it", "al", "ar", "st", "to", "nt", "ng",
        "se", "ha", "as", "ou", "io", "le", "co", "de",
        "bo", "rd", "fl", "ex", "gr", "id", "bt", "tn",
        "na", "av", "ca", "ad", "fo", "ot", "pr", "ro",
        "od", "uc", "ct", "em", "wr", "ra", "ap", "li"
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

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
            .tag_slot_names = kTagSlotNames,
            .type_slot_names = kTypeSlotNames,
            .default_slot_name = "slot",
            .css_semantic_bigrams = kCssSemanticBigrams,
            .analytics_attr_prefixes = kAnalyticsAttrPrefixes,
            .plumbing_exact_attrs = kPlumbingExactAttrs,
        };
    }
};

} // namespace eidos::packs
